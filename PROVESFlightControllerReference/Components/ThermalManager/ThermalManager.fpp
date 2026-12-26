module Components {
    @ Thermal Manager Component for F Prime FSW framework.
    @ Orchestrates temperature sensor readings from 11 TMP112 sensors
    passive component ThermalManager {
        ### Parameters ###
        @ Parameter for face temperature lower threshold in °C
        param FACE_TEMP_LOWER_THRESHOLD: F64 default -40.0 id 0

        @ Parameter for face temperature upper threshold in °C
        param FACE_TEMP_UPPER_THRESHOLD: F64 default 60.0 id 1

        @ Parameter for battery cell temperature lower threshold in °C
        param BATT_CELL_TEMP_LOWER_THRESHOLD: F64 default 5.0 id 2

        @ Parameter for battery cell temperature upper threshold in °C
        param BATT_CELL_TEMP_UPPER_THRESHOLD: F64 default 60.0 id 3

        @ Enum for temperature sensor types
        enum TempSensorType {
            FACE,
            BATTERY
        }

        sync input port run: Svc.Sched

        @ The number of face temperature sensors
        constant numFaceTempSensors = 5

        @ The number of battery cell temperature sensors
        constant numBattCellTempSensors = 4

        @ Port for face temperature sensors
        output port faceTempGet: [numFaceTempSensors] Drv.temperatureGet

        @ Port for battery cell temperature sensors
        output port battCellTempGet: [numBattCellTempSensors] Drv.temperatureGet

        @ Port for Pico temperature sensor
        output port picoTempGet: Drv.picoTemperatureGet

        @ Event for temperature reading below threshold
        event TemperatureBelowThreshold(sensorType: TempSensorType, sensorId: U32, temperature: F64) \
            severity warning low \
            format "{} temperature below threshold: Sensor {} at {} °C"

        @ Event for temperature reading above threshold
        event TemperatureAboveThreshold(sensorType: TempSensorType, sensorId: U32, temperature: F64) \
            severity warning low \
            format "{} temperature above threshold: Sensor {} at {} °C"

        ###############################################################################
        # Standard AC Ports: Required for Channels, Events, Commands, and Parameters  #
        ###############################################################################
        @ Port for requesting the current time
        time get port timeCaller

        @ Port for emitting telemetry
        telemetry port tlmOut

        @ Port for emitting events
        event port logOut

        @ Port for getting parameters
        param get port prmGetOut

        @ Port for setting parameters
        param set port prmSetOut

        @ Port for emitting text events
        text event port logTextOut

        @ Port for sending command registrations
        command reg port cmdRegOut

        @ Port for receiving commands
        command recv port cmdIn

        @ Port for sending command responses
        command resp port cmdResponseOut
            ### Face I2C switch probe and recovery (TCA4307 buffer + TCA9548A on i2c0) ###
        @ Read-only: report the switch reset line level and which of 0x70-0x77 answer a 1-byte read.
        @ Never addresses the INA219 power monitors at 0x40/0x41.
        sync command MUX_PROBE()

        @ Hold the switch and buffer reset line low for durationMs (1-100 ms), then MUX_PROBE
        sync command MUX_PULSE_RESET(durationMs: U8)

        @ ackMask bit n set = 0x70+n answered; ctrl = byte read from 0x77 (switch channel register)
        event MuxProbeResult(resetLineHigh: U8, ackMask: U8, ctrl: U8, rc77: I32) \
            severity activity high \
            format "Mux probe: reset line high {}, ack mask 0x{x}, ctrl 0x{x}, rc77 {}"

        @ The switch reset line was held low
        event MuxResetPulsed(durationMs: U8) severity activity high format "Mux reset held low {} ms"

        @ A switch reset line GPIO call failed
        event MuxGpioFailed(rc: I32) severity warning low format "Mux reset GPIO failed: {}"
    }
}
