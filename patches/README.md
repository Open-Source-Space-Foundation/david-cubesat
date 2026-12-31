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
