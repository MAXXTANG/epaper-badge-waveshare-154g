# epaper badge — Jiaoxi seven-segment weather clock

Target: Seeed Studio XIAO ESP32C3 + Waveshare 200 × 200 1.54inch e-Paper Module (G), with the eight-pin driver PCB. This sketch is separate from the S3 badge firmware and the one-shot C3 diagnostic.

## Wiring

| Module | XIAO label | GPIO |
| --- | --- | --- |
| VCC | 3V3 | — |
| GND | GND | — |
| DIN | D10 / MOSI | 10 |
| CLK | D8 / SCK | 8 |
| CS | D1 | 3 |
| DC | D2 | 4 |
| RST | D3 | 5 |
| BUSY | D4 | 6 |

Do not connect MISO. Connect the supplied XIAO antenna for Wi-Fi. There is no S3 onboard power-enable or battery-hold GPIO on this external module configuration.

## Use

1. On first boot, the panel shows a Wi-Fi QR code for `epaper-clock` and `192.168.4.1`. A 12-character key is generated and retained on the device; no device key is present in the source.
2. On iPhone, scan the QR with Camera and choose to join that Wi-Fi network, then open **http://192.168.4.1/** in Safari. If QR generation fails, the fallback displays the password as two larger six-character lines; enter both without spaces.
3. Select or enter an internet-connected **2.4 GHz** Wi-Fi network, enter its password, and save. Password fields are never prefilled or returned by status requests.
4. Stay on the page to check connection, time sync and weather retrieval. Setup and subsequent display updates obey a minimum 180-second cooldown, so the first clock screen can take around three minutes after the setup screen.
5. The clock fetches time via NTP and weather via HTTPS; the panel updates about every five minutes, taking around 20 seconds per refresh. It shows hours/minutes, temperature and relative humidity. The time on paper is a snapshot, not a continuously ticking clock. Refreshing ends with panel sleep.

The configuration AP stays available after connecting to the router. **Short-press XIAO BOOT (GPIO9) to toggle the entire display between 0° and 180°; no RST press is needed.** Direction is saved separately in NVS and restored at boot; the clock and setup QR both use the selected direction. Hold BOOT for two seconds to request the setup screen without toggling direction. Buttons are debounced; startup waits for BOOT to be released before accepting events. Serial status exposes desired `rotation`, `applied_rotation` and `rotation_pending`.

In v1.3, physical orientation requests have priority over scheduled weather downloads and the normal three-minute cooldown. If idle and at least **five seconds** have passed since the last frame, a flip starts at the worker's next check. If a frame is already refreshing, it completes first, then waits the remainder of the five-second gap before showing the requested direction. This is an explicit interactive exception for occasional orientation adjustment; routine weather updates and web weather-refresh requests retain the manufacturer's 180-second minimum interval. Each physical refresh still takes approximately 15–20 seconds.

Press once, then wait for that refresh to finish. Pressing again while queued switches the desired direction back; if it matches the currently applied direction, the pending flip is cancelled without an extra refresh. A saved event alone does not prove the new orientation was displayed: verify a completed frame and the applied direction. The old v1.2 behavior used the normal 180-second limit for BOOT as well, which made resetting first appear necessary because RST cleared the in-memory cooldown.

Wi-Fi settings and the AP key persist in the device's NVS. SSID and station password are stored together in one atomic NVS blob, with the same layout as earlier versions. They are not uploaded to GitHub. A configured device retains the paper image at boot until valid time and weather are available, avoiding a temporary blank-data clock while reconnecting.

If internet retrieval fails, previously valid readings remain and turn stale in the footer. Missing or invalid measurements show dashes, not zero. Staleness applies when the model timestamp is over an hour old, in the future, or the successful retrieval is over 30 minutes old. The page reports failed connections and invalid/old weather data. This firmware does not add BLE functionality.

## Data and location

- Location: Jiaoxi / Yilan, Taiwan. Coordinates **24.827236, 121.775160**, using the Tourism Administration's [Jiaoxi location](https://eng.taiwan.net.tw/m1.aspx?id=a12-00108&sno=0002106).
- Timezone: `CST-8` (Taiwan UTC+8), synchronized with NTP. During first setup the browser can provide an initial timestamp so HTTPS can validate certificates while NTP catches up.
- Weather: [Open-Meteo](https://open-meteo.com/) `current.temperature_2m` and `current.relative_humidity_2m`, with Unix timestamps. These are **outdoor model conditions**, not indoor sensor measurements. See [API documentation](https://open-meteo.com/en/docs) and [terms](https://open-meteo.com/en/terms).
- HTTPS uses the ESP32 core's built-in CA bundle with hostname/certificate verification. It does not use `setInsecure()`.
- The panel's manufacturer [recommends at least 180 seconds between updates](https://docs.waveshare.net/1.54inch_e-Paper_Module_G/). Routine updates and web weather-refresh requests use that limit; v1.3 BOOT orientation adjustment uses the explicit five-second interactive exception described above.

## Build

From the repository root, using the existing Arduino setup:

```sh
arduino-cli --config-file .dev/arduino-cli.yaml compile \
  --fqbn esp32:esp32:XIAO_ESP32C3:CDCOnBoot=default,PartitionScheme=huge_app,FlashMode=dio \
  --build-path .dev/build-xiao-weather-clock firmware/XiaoWeatherClock
```

Arduino-ESP32 3.3.12. **On this XIAO board definition `CDCOnBoot=default` means Enabled; `cdc` means Disabled.** The 3 MB app partition leaves space for HTTPS, Wi-Fi and the setup page; OTA is not implemented.

At 115200 baud, USB serial accepts `STATUS`, `SELFTEST` and `SETUP`, each followed by a newline. `SELFTEST` checks weather parsing, including missing/null values, out-of-range humidity, negative temperature and legitimate zero humidity. The raw serial status includes the network name but never either Wi-Fi password. An explicit local USB `APINFO` command can recover the generated setup-AP key; it is never exposed by an HTTP endpoint or routine logs. Keep any recovery output, runtime logs and full device Flash backups private. QR generation uses the Espressif QR component bundled with the installed Arduino core.

Native canvas validation (no hardware access):

```sh
c++ -std=c++17 -fsanitize=address,undefined -fno-omit-frame-pointer \
  tools/test_clock.cpp firmware/XiaoWeatherClock/font8.cpp -o .dev/test_clock
.dev/test_clock .dev/clock-preview.ppm
```

The native test covers seven-segment raster shapes, palette values, clipped drawing and extreme/missing readings. `docs/clock-preview.png` uses the exact drawing code with **illustrative values**. `docs/clock-setup-preview.png` uses a localhost-only mock server, also with illustrative values; it cannot configure the physical device.

## References and third-party code

- [Seeed Clock_Digital example](https://github.com/Seeed-Studio/Seeed_GFX/blob/master/examples/ePaper/Basic/Clock_Digital/Clock_Digital.ino): electronic-paper seven-segment clock reference.
- [desiFish/EPaper-Display-Weather-Clock](https://github.com/desiFish/EPaper-Display-Weather-Clock): XIAO C3 weather-clock architecture reference; its 4.2-inch display firmware is not used here.
- [romkey/e-ink-clock](https://github.com/romkey/e-ink-clock): NTP/weather clock reference.
- [keshikan/DSEG](https://github.com/keshikan/DSEG): seven-segment style reference; no DSEG font files or glyph data are copied. Segment geometry in `ClockCanvas.h` is drawn directly.

The G driver derives from the previously verified Waveshare source with local BUSY timeout handling. The XIAO port uses hardware SPI at 1 MHz, mode 0, with explicit pins and CS/DC setup/hold delays, following the external module's [official Arduino SPI approach](https://github.com/waveshareteam/e-Paper/blob/master/E-paper_Separate_Program/1in54_e-Paper_G/Arduino_R4/DEV_Config.cpp). Refresh completion also requires BUSY transitions and a plausible duration, not merely a timeout-free call. `font8.cpp` and `fonts.h` retain their STMicroelectronics notices. Read [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md). The main S3 sketch and its device secrets are unchanged.

## Hardware validation — 2026-10-31

- Native canvas tests passed with AddressSanitizer and UndefinedBehaviorSanitizer; setup-page JavaScript passed `node --check`.
- Setup page and network-selection controls were checked in a localhost mock using illustrative data. No real network password was entered into the mock.
- The chosen Jiaoxi Open-Meteo endpoint was read successfully from the Mac and returned numeric temperature, humidity and Unix time fields.
- Initial C3 weather-clock bring-up with the inherited software SPI returned too quickly and did not change the physical screen. Moving startup before Wi-Fi did not resolve it. Reflashing the known-working diagnostic again produced a normal 19,880 ms refresh, isolating the failure to the new firmware rather than current wiring.
- Ported the clock to explicit 1 MHz hardware SPI. The setup frame then completed in 20,412 ms with BUSY low observed and three transitions. Firmware parsing self-tests passed. This validates the setup-frame transaction; visual confirmation and actual device internet/clock tests are tracked separately.
- Pre-QR hardware-SPI build: 1,274,887 bytes of program storage reported by Arduino CLI, with 49,012 bytes of global RAM. USB flashing hashes verified. Setup was subsequently revised to a large Wi-Fi QR code because the 1.54-inch screen's full-line password was difficult to read.
- Version 1.1 adds the Wi-Fi QR code and explicit local USB key recovery. Its setup refresh completed in 20,411 ms with three BUSY transitions; self-tests passed. Compiled program size is 1,284,565 bytes, with 49,012 bytes of globals.
- User confirmed saving the home Wi-Fi configuration. Device connected, had a valid Taiwan local clock, and completed certificate-verified HTTPS requests for Jiaoxi weather. API readings at 2026-10-31 22:00 local were 21.8 °C and 100% RH. This is an observed test sample, not a value embedded in the firmware.
- After the 180-second cooldown, the panel woke from sleep while Wi-Fi remained connected and completed the first clock frame in 20,414 ms, with three BUSY transitions. Device reported `READY`, `display_ok=true`, `busy=false`, last display `2026-10-31 22:05`, and the next update queued for about five minutes later.
- User confirmed the physical panel fully displays the seven-segment time, temperature and humidity: 「已完整顯示，時間與溫濕度都看得到」. Initial setup, actual internet weather retrieval and the first clock display are verified. Power-cycle recovery and later periodic refreshes were not separately tested.

### Version 1.2 — BOOT direction toggle

- Added 0°/180° packed-frame rotation and persistent direction, while retaining BOOT long-press setup.
- Native ASan/UBSan tests compare every rotated pixel to the opposite source coordinate across all four colors, verify an exact two-rotation round trip, and check debounce plus short/long event separation.
- Compiled successfully: 1,285,685 bytes program storage; 49,044 bytes global RAM.
- The working v1.1 application was backed up locally before upgrading; its SHA-256 matches the previously validated build.
- v1.2 flashing hashes verified. After restart, saved Wi-Fi settings reconnected automatically and real time/weather were fetched before the first clock frame. That frame completed in 14,389 ms with normal BUSY transitions and `display_ok=true`.
- Actual BOOT short presses were observed as `0 → 180 → 0`, with `saved=1` on both writes. Two requests before a refresh can leave the final desired direction equal to the starting direction; matching desired/applied state alone is not evidence of a new rotated frame.
- A later live status reported `applied_rotation=180` while returning to the requested 0°. The return frame completed in 20,435 ms with three BUSY transitions and `display_ok=true`, `rotation=0`, `applied_rotation=0`, `rotation_pending=false`. User visual confirmation of the direction changes is pending.
- In a controlled single-press test, a scheduled 0° weather update completed just before the press, restarting the cooldown. A real `BUTTON rotation=180 saved=1` event was then observed. After the cooldown, a **new** `DISPLAY DONE ... rotation=180` frame completed in 20,418 ms with three BUSY transitions, followed by `rotation=180`, `applied_rotation=180`, `rotation_pending=false`, `busy=false`, and `display_ok=true` at 22:38 local. The device is left at 180° awaiting visual confirmation, rather than asking the user to judge within a fixed 30-second window.

### Version 1.3 — flip without resetting (2026-10-31)

- User reported that RST followed by BOOT appeared necessary. Logs showed valid button events, while the shared three-minute cooldown delayed the frame; RST cleared that in-memory gate. Split interactive orientation timing from normal weather refresh timing.
- BOOT orientation differences now take priority over starting scheduled HTTPS requests and need only a five-second gap after the previous frame. A press during a frame waits for completion; matching the currently applied direction cancels a pending flip. Normal automatic/web weather requests keep the 180-second minimum and approximately five-minute automatic schedule.
- ASan/UBSan tests passed for five-second manual timing, the separate regular cooldown, cancelled requests, timer wrap, button events and every rotated pixel. Build: 1,285,935 bytes program storage, 49,044 bytes globals. Flash hashes verified; v1.2 application backed up and matched its recorded SHA-256.
- At boot v1.3 restored saved Wi-Fi and 180° orientation, fetched valid time/weather and completed that frame in 20,409 ms.
- Without a user RST press, received `BUTTON rotation=0 saved=1 refresh=priority`, immediately followed in the log by `DISPLAY BEGIN`. The 0° frame completed in 20,408 ms with three BUSY transitions. Final status at 23:47 local: `rotation=0`, `applied_rotation=0`, `rotation_pending=false`, `busy=false`, `display_ok=true`.
- User confirmed: **「有，只按 BOOT 就刷新並切回正常方向」**. The no-RST short-press workflow is physically verified.
