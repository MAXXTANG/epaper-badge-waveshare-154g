# XIAO ESP32C3 + external 1.54inch e-Paper Module (G)

Standalone hardware diagnostic; it does not install the S3 Wi-Fi/BLE badge application.
Use only with the 200 × 200 black/white/red/yellow G panel, with its eight-pin driver PCB.

| Module | XIAO label | GPIO |
| --- | --- | --- |
| VCC | 3V3 | — |
| GND | GND | — |
| DIN | D10 | 10 |
| CLK | D8 | 8 |
| CS | D1 | 3 |
| DC | D2 | 4 |
| RST | D3 | 5 |
| BUSY | D4 | 6 |

Leave D9/MISO disconnected. This external module has no S3 onboard EPD power-enable signal.
Connect the XIAO's supplied antenna for Wi-Fi testing.

From the repository root, using the existing isolated Arduino setup:

```sh
arduino-cli --config-file .dev/arduino-cli.yaml compile \
  --fqbn esp32:esp32:XIAO_ESP32C3:CDCOnBoot=default \
  --build-path .dev/build-xiao154g-test firmware/Xiao154GTest
```

The USB serial interface is 115200 baud. Commands end with a newline:

- `STATUS`: report firmware identity, BUSY input and free heap.
- `TEST`: initialize the panel, display a C3 G title and four numbered white/black/red/yellow blocks, then put the panel to sleep. Initialization has a 40-second BUSY timeout. Wait at least five seconds between tests.
- `WIFI`: scan nearby networks, report count and strongest RSSI without logging network names, then turn off the radio. This checks scanning only, not internet access.

Rebooting does not refresh the panel automatically. `TEST SIGNALS_OK` requires an observed BUSY-low period, an edge and at least three seconds of refresh time. A person must still confirm the displayed image; this SPI connection has no pixel readback.

The copied Waveshare G driver preserves upstream notices and the existing local BUSY timeout. The board-specific configuration and diagnostic pattern are separate from `firmware/EpaperBLE/`; that S3 firmware and its pins are unchanged. Device Flash backups and runtime logs stay in ignored `backups/` and `.dev/`.

## Hardware validation — 2026-10-31

- Detected ESP32-C3 revision 0.4 with 4 MB Flash. Saved the original complete Flash locally before testing.
- Compiled with Arduino-ESP32 3.3.12, `CDCOnBoot=default` (Enabled for this board), and verified USB CDC compile flag is 1. On this particular board definition, the option value `cdc` means Disabled.
- Wrote the bootloader, partition table, OTA initialization data and diagnostic application; esptool confirmed their hashes and restarted the device.
- Display refresh: 19,875 ms; BUSY low observed with two edges; driver reported no timeout and entered sleep afterward.
- User confirmed the C3 G title and complete white/black/red/yellow pattern on the physical panel.
- Wi-Fi scan found 13 networks, strongest RSSI −54 dBm. Association and internet access were not tested; BLE was not tested.
- Final serial status: `tested=1 driver_ok=1`. The radio is turned off after the scan and reboots do not refresh the panel.
