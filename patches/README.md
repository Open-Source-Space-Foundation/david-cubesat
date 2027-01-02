# Patches Directory

This directory contains patches that are automatically applied to git submodules during the build process.

## zephyr-veml6031-data-ready-timeout.patch

This patch bounds the `while (1)` data-ready poll in `veml6031_perform_single_measurement` (`drivers/sensor/vishay/veml6031/veml6031.c` in `lib/zephyr-workspace/zephyr`). After the integration-time sleep, the driver polls for at most one more integration time plus 10 ms, then returns `-ETIMEDOUT`. It also returns early if the read that clears the data-ready flag fails.

**Why:** The 1 Hz rate group reads every face's VEML6031 through ADCS and Veml6031Manager. If the data-ready flag never sets (the sensor was reset to shutdown, or another caller consumed the clear-on-read flag), the rate group spins forever. The watchdog kick and the health ping stop, and the board reboots (#538). With the patch, the worst case is 2 × integration time + 10 ms (60 ms at the default 25 ms), plus a `SensorSampleFetchFailed` event.

**Status:** Upstream candidate. Upstream Zephyr main still has the unbounded loop. Delete this patch and its `make submodules` step once the pinned Zephyr has the fix.

**Application:** `make submodules` applies this patch, with a reverse-apply check so that a second run does not fail. After it runs, `git status` shows `lib/zephyr-workspace/zephyr` as modified. This is expected. Do **not** commit the submodule pointer.

## fprime-gds-version.patch

This patch updates the `fprime-gds` version requirement in `lib/fprime/requirements.txt` from 4.1.0 to 4.1.1a2.

**Why:** The project requires fprime-gds 4.1.1a2 for specific features:
- file-uplink-cooldown argument
- file-uplink-chunk-size argument

The patch is automatically applied by the `make submodules` target to ensure version consistency and eliminate the version mismatch warning.

**Application:** This patch is applied automatically when running `make submodules` (or `make` which includes that target).

**Note:** After applying this patch, `git status` will show `lib/fprime` as modified. This is expected and should **not** be committed. The patched state is reapplied automatically on each `make submodules` run.

## zephyr-tca954x-reset-hold.patch

This patch makes the TCA954x mux driver (`drivers/i2c/i2c_tca954x.c`) hold the RESET line asserted for 10 ms at init, then release it. The stock driver configures the pin as an output without an initial level and releases it at once, so the switch may see no real reset pulse. To keep the function's size (0x114 B) and the flight image layout unchanged, the patch drops the two `ready` checks; the I2C and GPIO controllers init at earlier priorities.

**Why:** On Electra and on a v5e bench board, the face switch at 0x77 does not answer after boot, and a 10 ms pulse while running (`thermalManager.MUX_PULSE_RESET`) brings it back. The cause is still under test on the bench.

**Application:** `make submodules` applies it, like the VEML6031 patch.

## zephyr-i2c-dw-tx-empty-storm.patch

This patch is PCR #668: `i2c_dw_data_ask` masks TX_EMPTY when it can't ask for more bytes, and the RX_FULL path unmasks it again, so a missing byte can't re-enter the ISR forever.

**Size-neutral for Electra:** the fix grows `i2c_dw_isr` by 24 B. To keep the flight image layout (and the over-the-air patch small), `i2c_dw_initialize` drops the DesignWare magic-key check and the IC_CON high-speed probe. On RP2350 the key always matches and the block has no high-speed mode, so `support_hs_mode` is always false there.

## fprime-zephyr-lora-failed-send-recovery.patch

This patch makes `Zephyr::LoRa` (`lib/fprime-zephyr/fprime-zephyr/Drv/LoRa/LoRa.cpp`) treat a transmit that fails while transmit is ENABLED the same way as a deferred one: `run` sends one recovery SUCCESS (on Electra, where RSSI deferral is off, on the next 1 Hz tick), so `loraRetry` (Svc.ComRetry) resends the frame. After three failed resends ComRetry drops the frame and passes the FAILURE up, and the owed SUCCESS that follows lets the downlink carry on. A frame that arrives during `CONTINUOUS_WAVE` is now resent about once a second and dropped after three resends, instead of stalling the downlink.

**Why:** Before the patch, one `SendFailed` (TX-done timeout) or `ConfigurationFailed`, or a frame that arrives during `CONTINUOUS_WAVE`, left ComRetry in RETRYING waiting for a SUCCESS that nothing sends while transmit stays ENABLED. The downlink stopped until a reboot, and `TRANSMIT ENABLED` could not clear it. Electra's 12-29 silence fits this (ops thread "Find why Electra went silent after patch"). The patch does not remove whatever makes a transmit fail.

**Size-neutral for Electra:** the fix keeps `LoRa::dataIn_handler` at its v2.0.3 size (0x104 B), so no later code moves and the over-the-air patch from v2.0.3 stays about 4 KB. The busy-clock start moves from `dataIn_handler` into `checkChannel`, which Electra compiles out because its RSSI deferral is off (`RSSI_BUSY_THRESHOLD_DBM` 32767). `dataIn_handler` reads the buffer size once, drops the null-device assert (`device_is_ready()` is false for a null device, so the next assert still covers it), and pads with two `nop`s. The image grows 8 B only because `lib/fprime-zephyr` now builds as `-dirty` in the version string at the end of rodata.

**Limit:** with RSSI deferral on (not on Electra), a resend after a failed transmit that finds the channel busy reads the busy clock of an earlier episode, so `run` releases it at once and the resend goes out forced instead of waiting up to `MAX_TX_DEFER_MS`, counting a `TransmitsForced` and logging a `ChannelBusyTimeout` with a meaningless `busy_ms`. Fixing that needs a separate state, which would cost code size in `dataIn_handler`.

**Application:** `make submodules` applies it. `git status` then shows `lib/fprime-zephyr` as modified. Do **not** commit the submodule pointer.

## fprime-zephyr-lora-stuck-radio-reboot.patch

Applied after `fprime-zephyr-lora-failed-send-recovery.patch`. `Zephyr::LoRa` counts its failed sends, and reboots the board (`sys_reboot(SYS_REBOOT_COLD)`, the same call as ground `COLD_RESET`) once every send has failed for `STUCK_REBOOT_MS` (10 min on Electra) and at least `STUCK_MIN_FAILURES` (20) sends have failed in that streak. Any successful send resets the count. A pause of more than `STUCK_MAX_GAP_MS` (2 min) between failed sends starts a new streak.

**Why:** the failed-send recovery patch retries each frame three times and then moves on, which clears a one-off failure. If the radio chip itself stays stuck, every retry fails and the satellite stays silent until the ground commands a reset, as on 12-30. A reboot re-runs the radio driver's init (chip reset pulse and full configuration) and clears every queue.

**What never counts:** only real send attempts (`transmit()`) count. Frames dropped while transmit is DISABLED, deferred for channel energy, or sent during `CONTINUOUS_WAVE` never reach `transmit()`. Those pauses also break the streak, so the 10 minutes start again after them. `TRANSMIT DISABLED` stops any further automatic reboot.

**Loop bound:** the count lives in RAM and starts at zero on every boot, so two automatic reboots are at least 10 minutes of failed sends apart. A radio that never recovers reboots the board every 10 minutes plus the time from boot to its first send, until the ground sends `TRANSMIT DISABLED`. That holds only until the next boot, because the startup sequence enables transmit again. `STUCK_REBOOT_MS` is a compile-time constant, so turning the check off for good takes another image. It never fires if frames are more than `STUCK_MAX_GAP_MS` apart (`downlinkDelay` DIVIDER 1200 or more at 10 Hz).

**After the reboot:** the reboot skips `prepareForReboot`, so ModeManager reads it as an unintended reboot and enters SAFE_MODE (reason SYSTEM_FAULT), which turns the faces off and does not clear by itself. On Electra the boot sequence `/seq/startup_OTA.bin` ends with `EXIT_SAFE_MODE`, so the satellite is back in NORMAL about 13 s after boot (seen in SITL). The LoRa deframer already saves its sequence number every second, so the reboot loses at most the last second of it. No event marks the reboot: on the ground it looks like any other unintended reboot (UnintendedRebootDetected, BootCount up) after a silence of at least 10 minutes. An unconfirmed (TEST) image falls back to the confirmed one at this reboot, as at any reset.

**Small behavior change:** a successful send now clears the `SendFailed` and `ConfigurationFailed` event throttles after receive is re-armed instead of before. If that re-arm fails while the throttle is full, its one `ConfigurationFailed(Receive)` event is dropped.

**Size-neutral for Electra:** the patch keeps every existing symbol's size and the component's layout, so the over-the-air patch from v2.0.4 is 3,518 B. The three counters sit in existing padding holes of `Zephyr::LoRa` (728 B before and after) and have no initializers, since the instance is static and starts zeroed. `transmit()` hands the success-side throttle clears to `checkRadioStuck()` and pads with two `nop`s to keep 0xFC B. On ARM, `checkRadioStuck()` is placed in `.gnu.linkonce.r.lora_stuck`, which the linker puts after all other read-only data (the image end). Electra runs without an MPU, so flash there is executable. The dictionary does not change. Other builds of fprime-zephyr leave `STUCK_REBOOT_MS` at 0 (never).
