// ======================================================================
// \title  ThermalManager.cpp
// \brief  cpp file for ThermalManager component implementation class
// ======================================================================

#include "PROVESFlightControllerReference/Components/ThermalManager/ThermalManager.hpp"

#include <Fw/Types/Assert.hpp>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>

namespace Components {

// ----------------------------------------------------------------------
// Component construction and destruction
// ----------------------------------------------------------------------

ThermalManager::ThermalManager(const char* const compName) : ThermalManagerComponentBase(compName) {}

ThermalManager::~ThermalManager() {}

// ----------------------------------------------------------------------
// Handler implementations for typed input ports
// ----------------------------------------------------------------------

void ThermalManager::run_handler(FwIndexType portNum, U32 context) {
    Fw::Success condition;

    // Face temp sensors
    for (FwIndexType i = 0; i < this->getNum_faceTempGet_OutputPorts(); i++) {
        const F64 temperature = this->faceTempGet_out(i, condition);
        if (condition == Fw::Success::SUCCESS) {  // Only evaluate thresholds if temperature reading was successful
            this->evaluateTemperatureThreshold(i, temperature, this->faceAboveTemperatureThrottleActive[i],
                                               this->faceBelowTemperatureThrottleActive[i],
                                               Components::ThermalManager_TempSensorType::FACE);
        }
    }

    // Battery cell temp sensors
    for (FwIndexType i = 0; i < this->getNum_battCellTempGet_OutputPorts(); i++) {
        const F64 temperature = this->battCellTempGet_out(i, condition);
        if (condition == Fw::Success::SUCCESS) {  // Only evaluate thresholds if temperature reading was successful
            this->evaluateTemperatureThreshold(i, temperature, this->battCellAboveTemperatureThrottleActive[i],
                                               this->battCellBelowTemperatureThrottleActive[i],
                                               Components::ThermalManager_TempSensorType::BATTERY);
        }
    }

    // Pico temp sensor
    this->picoTempGet_out(0, condition);
}

// ----------------------------------------------------------------------
// Private helper methods
// ----------------------------------------------------------------------

void ThermalManager::evaluateTemperatureThreshold(U32 idx,
                                                  F64 temperature,
                                                  bool& aboveTemperatureThrottleActive,
                                                  bool& belowTemperatureThrottleActive,
                                                  Components::ThermalManager_TempSensorType sensorType) {
    // Initialize parameter values
    Fw::ParamValid param_valid;
    F64 lowerThreshold = 0.0;
    F64 upperThreshold = 0.0;

    switch (sensorType) {
        case Components::ThermalManager_TempSensorType::FACE:
            lowerThreshold = this->paramGet_FACE_TEMP_LOWER_THRESHOLD(param_valid);
            upperThreshold = this->paramGet_FACE_TEMP_UPPER_THRESHOLD(param_valid);
            break;
        case Components::ThermalManager_TempSensorType::BATTERY:
            lowerThreshold = this->paramGet_BATT_CELL_TEMP_LOWER_THRESHOLD(param_valid);
            upperThreshold = this->paramGet_BATT_CELL_TEMP_UPPER_THRESHOLD(param_valid);
            break;
        default:
            FW_ASSERT(0, sensorType);  // Invalid temperature sensor type
    }

    // Check below temperature threshold
    if (!belowTemperatureThrottleActive && temperature < lowerThreshold) {
        belowTemperatureThrottleActive = true;
        aboveTemperatureThrottleActive = false;
        this->log_WARNING_LO_TemperatureBelowThreshold(sensorType, idx, temperature);
        return;
    }
    if (temperature > (lowerThreshold + ThermalManager::DEBOUNCE_ERROR)) {
        belowTemperatureThrottleActive = false;
    }

    // Check above temperature threshold
    if (!aboveTemperatureThrottleActive && temperature > upperThreshold) {
        aboveTemperatureThrottleActive = true;
        belowTemperatureThrottleActive = false;
        this->log_WARNING_LO_TemperatureAboveThreshold(sensorType, idx, temperature);
        return;
    }
    if (temperature < (upperThreshold - ThermalManager::DEBOUNCE_ERROR)) {
        aboveTemperatureThrottleActive = false;
    }
}

namespace {
const struct device* const kMuxBus = DEVICE_DT_GET(DT_BUS(DT_NODELABEL(tca9548a)));
const struct gpio_dt_spec kMuxReset = GPIO_DT_SPEC_GET(DT_NODELABEL(tca9548a), reset_gpios);
constexpr U8 kMuxFirstAddr = 0x70;
constexpr U8 kMuxAddr = 0x77;
}  // namespace

// Input stays enabled so the pad reads the real line; the pin keeps driving it inactive (high).
bool ThermalManager ::muxProbe() {
    int rc = gpio_pin_configure_dt(&kMuxReset, GPIO_INPUT | GPIO_OUTPUT_INACTIVE);
    if (rc != 0) {
        this->log_WARNING_LO_MuxGpioFailed(rc);
        return false;
    }
    U8 lineHigh = static_cast<U8>(gpio_pin_get_raw(kMuxReset.port, kMuxReset.pin) == 1);
    U8 ackMask = 0;
    U8 ctrl = 0;
    I32 rc77 = 0;
    for (U8 n = 0; n < 8; n++) {
        U8 byte = 0;
        rc = i2c_read(kMuxBus, &byte, 1, kMuxFirstAddr + n);
        if (rc == 0) {
            ackMask |= static_cast<U8>(1U << n);
        }
        if (kMuxFirstAddr + n == kMuxAddr) {
            ctrl = byte;
            rc77 = rc;
        }
    }
    this->log_ACTIVITY_HI_MuxProbeResult(lineHigh, ackMask, ctrl, rc77);
    return true;
}

void ThermalManager ::MUX_PROBE_cmdHandler(FwOpcodeType opCode, U32 cmdSeq) {
    this->cmdResponse_out(opCode, cmdSeq, this->muxProbe() ? Fw::CmdResponse::OK : Fw::CmdResponse::EXECUTION_ERROR);
}

void ThermalManager ::MUX_PULSE_RESET_cmdHandler(FwOpcodeType opCode, U32 cmdSeq, U8 durationMs) {
    if (durationMs < 1 || durationMs > 100) {
        this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::VALIDATION_ERROR);
        return;
    }
    int rc = gpio_pin_set_dt(&kMuxReset, 1);
    k_msleep(durationMs);
    int rc2 = gpio_pin_set_dt(&kMuxReset, 0);
    if (rc != 0 || rc2 != 0) {
        this->log_WARNING_LO_MuxGpioFailed(rc != 0 ? rc : rc2);
        this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::EXECUTION_ERROR);
        return;
    }
    this->log_ACTIVITY_HI_MuxResetPulsed(durationMs);
    k_msleep(5);
    this->cmdResponse_out(opCode, cmdSeq, this->muxProbe() ? Fw::CmdResponse::OK : Fw::CmdResponse::EXECUTION_ERROR);
}

}  // namespace Components
