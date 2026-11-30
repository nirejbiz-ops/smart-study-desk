# Smart Study Desk

Browser dashboard, Cloudflare Worker + D1 API, ESP32 sync client, and a terminal device simulator. The timer is stored in D1. Brown noise plays **only on the browser device** using the `BrownNoise` AudioWorklet copied from the locally available FM Focus Mode deliverable.

## Source inspection and assumptions

- Inspected `2026-11-14/create-a-website-at-fm-jerindev/outputs/fm-focus-mode`: reused `src/audio.ts`, `public/brown-noise-processor.js`, and its liquid-glass engine/component. FM is documented there as a browser-only Cloudflare Pages site. The live `fm.jerindev.in` page was unavailable to the browsing tool, so deployed parity was not independently confirmed.
- No original ESP32 firmware, display model, pin map, or backend repository was found in the accessible Codex workspace. A connected board was later identified as ESP32-D0WD-V3 with 4 MB flash through a CP2102 USB bridge. An OLED acknowledged at I²C address `0x3C` on SDA 21 / SCL 22. The first 128×64 test clipped on the narrow panel; the test sketch and main firmware now use a 128×32 layout. The exact display controller model has not been independently identified. No physical speaker is used.
- A later deployment session had Cloudflare Worker, D1, and custom-domain access. The Worker is deployed at `https://desk.jerindev.in`; Cloudflare created the custom-domain DNS record. The physical ESP32 now runs the API firmware.

## Local run

Requires Node 20+, pnpm, and a Cloudflare account only for deployment. On first setup:

```sh
pnpm install
cp firmware/include/secrets.example.h firmware/include/secrets.h
```

For local API testing create `.dev.vars` (ignored by Git):

```text
DEVICE_TOKEN=choose-an-independent-random-device-token
```

Run in separate terminals:

```sh
pnpm exec wrangler d1 migrations apply smart-study-desk --local
pnpm api
pnpm dev
DEVICE_TOKEN=your-device-token node simulator/device.mjs
```

Open `http://127.0.0.1:5173`. Vite proxies `/api` to Wrangler on 8787. The simulator displays the current phase, countdown, status, and version every second. Type `offline` and `online` in its terminal to test loss and recovery. For a production-like page, run `pnpm build` and use Wrangler on `http://127.0.0.1:8787`.

The local check scripts use a `dev-device-token` default. Set a matching environment value when using another local device token:

```sh
DEVICE_TOKEN=... node simulator/verify.mjs
node simulator/phase-verify.mjs
```

`phase-verify.mjs` forces the local D1 deadline into the past and verifies one server-owned phase transition. It is local-test only.

## Timer protocol

- The dashboard opens without a password. Anyone who can reach the public site can view and control the timer. Dashboard POSTs require the exact same Origin. The device token remains private and is never sent to the browser.
- `GET /api/state` returns authoritative phase (`focus` / `break`), status (`idle` / `running` / `paused`), end time, remaining time, durations, monotonic state version, server time, and device heartbeat status.
- `POST /api/action` accepts `{id, type, expectedVersion}`. `type` is `start`, `pause`, `resume`, `reset`, or `settings` with `focusMinutes` and `breakMinutes`. UUID command IDs make retries idempotent; a stale expected version returns 409. Duration changes affect subsequent phases; an idle focus duration also updates the initial countdown.
- `POST /api/device/sync` requires `Authorization: Bearer <DEVICE_TOKEN>` and `{deviceId:"desk-1",appliedVersion}`. It returns the desired state and server time. Device reports are heartbeats. Repeated syncs never lower the recorded applied version.
- The Worker checks expired deadlines before reading or changing state. It advances to the correct phase with a compare-and-swap D1 update and increments the version for every elapsed transition. Reloads and concurrent requests cannot repeat a transition. A paused timer stores remaining milliseconds; running countdowns use the end time and last server clock offset. Both browser and device keep a running countdown during a short outage, then accept only equal or newer versions after reconnect.
- Desk status is `connected` when a heartbeat arrived in the last six seconds with the current version applied, `syncing` when the heartbeat is recent but behind, and `offline` otherwise.

Audio preference and volume are browser-local. The focus-only switch starts brown noise in a running focus phase and stops it in a break or paused phase. Manual Play overrides that schedule until stopped. Start Focus attempts to unlock audio in the click handler; `Enable sound` appears if the browser blocks playback. Browser refresh may require a new gesture due to browser autoplay policy.

## All connections

| From | To | Connection and configuration |
| --- | --- | --- |
| Browser at `desk.jerindev.in` | Same-origin Worker | HTTPS `/api/state`, `/api/action`; browser polls state every 2 seconds. No dashboard password. |
| Worker | D1 database | `DB` binding; `timer_state`, `commands`, and `device_status` tables from migration `0001_init.sql`. |
| ESP32 | Wi-Fi access point | 2.4 GHz Wi-Fi credentials in ignored `firmware/include/secrets.h`. |
| ESP32 | Worker | Outbound HTTPS `POST /api/device/sync` every ~2 seconds with unique bearer `DEVICE_TOKEN`; validates TLS with the Arduino core 3.x CA bundle (or `ROOT_CA_PEM` on older cores); receives desired state and server time. No port forwarding or inbound ESP32 connection. |
| ESP32 | OLED (assumed) | SSD1306 I²C: `3V3 → VCC`, `GND → GND`, `GPIO 21 → SDA`, `GPIO 22 → SCL`. Confirm display voltage and actual pinout before wiring. |
| ESP32 | HC-SR04 | `GPIO 5 → TRIG`, `ECHO → voltage divider → GPIO 18`, `5V/VIN → VCC`, `GND → GND`. Never connect the sensor's 5V ECHO directly to an ESP32 input. |
| Browser | Audio output | Web Audio API → browser device speaker/headphones. The engine is copied from the local FM project; there is no runtime request to `fm.jerindev.in`. |
| Cloudflare | Custom domain | Route Worker to `desk.jerindev.in`, ensure DNS is proxied through Cloudflare and HTTPS is active. Not configured in this session. |

No physical audio wiring is required for this version. The OLED wiring above is an assumption until the original desk hardware details are supplied.

## ESP32 flashing

1. Copy `firmware/include/secrets.example.h` to `firmware/include/secrets.h` and fill the deployed `DEVICE_TOKEN`, API URL, and verified buzzer/LED GPIO configuration. The real file is ignored by Git. Wi-Fi can be supplied through the device setup hotspot rather than compiled into the file. With ESP32 Arduino core 3.x, the built-in CA bundle verifies TLS; older cores require a valid `ROOT_CA_PEM`.
2. The confirmed wiring is I²C address `0x3C`, SDA 21, SCL 22. The display code now uses `U8G2_SSD1306_128X32_UNIVISION_F_HW_I2C`. Confirm the text visually before treating the controller model as certain.
3. From `firmware/`, run `pio run -t upload` and `pio device monitor`. Set the correct board and upload port in `platformio.ini` if needed.
   On this Windows computer, the installed Arduino IDE toolchain can instead build and flash through `powershell -File firmware/flash.ps1 -Port COM8`. Add `-Provision` to permit placeholder Wi-Fi and an unconnected buzzer while setting up the device. Without that flag, the script refuses those placeholders. It uses a 2 MB application partition without a filesystem to fit the firmware.
4. Confirm the dashboard moves from `offline` to `syncing` to `connected`, then start, pause, resume, and reset. The sketch polls every two seconds and retains its last countdown while Wi-Fi is out.

When no usable Wi-Fi credentials are saved, the desk opens a temporary WPA2 setup hotspot. The OLED shows its `Desk-XXXX` name and password. Connect a phone to that hotspot, visit `http://192.168.4.1`, enter a **2.4 GHz** router SSID and password, and submit. The credentials are stored in ESP32 NVS and the desk restarts. If the network later becomes unreachable for 45 seconds, setup mode returns so the credentials can be changed. The PC does not need to stay on after setup.

### Buzzer wiring

The main firmware reads `BUZZER_PIN` and `BUZZER_ACTIVE` from the ignored `firmware/include/secrets.h`. The user's wiring diagram shows a three-pin buzzer module: `S → GPIO4 (D4)`, `VCC → 3.3V`, `GND → GND`. The firmware currently drives its signal active high. Its module type and trigger polarity have not been physically confirmed. Use an appropriate driver transistor if the buzzer current exceeds a GPIO's rating. At boot, the OLED labels a short test of the buzzer output.

A break start makes two short beeps; a break end makes three. Beeps are scheduled without blocking the countdown, and a locally predicted phase transition is reconciled with the server version without repeating its alert. After a long outage, old missed alerts are skipped rather than played late.

The HC-SR04 takes a short reading every 250 ms using a GPIO interrupt for the echo pulse. Two readings within 80 cm mark someone nearby. The OLED then shows a QR code for `https://desk.jerindev.in`; five seconds without a nearby reading restores the timer. The 128×32 panel fits the QR at one pixel per module, so camera scanning should be checked on the physical OLED. HTTPS sync runs in a separate FreeRTOS task; the OLED continues to redraw about every 250 ms and the displayed seconds should change once a second even if an API request stalls. Serial output reports the largest redraw gap every ten seconds.

On ESP32 Arduino core 3.x, TLS uses the core's built-in trusted CA bundle. The device first obtains network time so it can check certificate validity. The `ROOT_CA_PEM` field is only for older Arduino cores that lack the built-in bundle. Do not use insecure TLS mode.

## Cloudflare deployment and domain

1. **Done:** Created D1 database `smart-study-desk`, applied `0001_init.sql`, and recorded its ID in `wrangler.jsonc`.
2. **Done:** Set a unique Cloudflare Worker `DEVICE_TOKEN` secret for ESP32 sync. Its value is absent from frontend source and committed firmware.
3. **Done:** Ran `pnpm build`, deployed the Worker, and attached `desk.jerindev.in` as a Cloudflare custom domain through the `routes` entry. HTTPS, state, and device sync returned 200 on the live hostname.
4. **For future updates:** Run `pnpm build` and `pnpm exec wrangler deploy`. Apply any new D1 migrations with `pnpm exec wrangler d1 migrations apply smart-study-desk --remote` before deploying code that needs them.
5. **Done for dashboard sync:** The main firmware was flashed to COM8 with the confirmed 2.4 GHz network and LED pins. The board reported state version 5, then applied live dashboard actions through version 10. A later user wiring diagram showed that the buzzer signal is on GPIO25, not GPIO18. The corrected firmware flashed successfully, and the live API recorded a fresh heartbeat after reboot. Press EN/RESET to rerun the OLED-labeled output test and confirm the visible LEDs and audible buzzer.

## Verification status

- Passed: TypeScript and Vite production build; local Wrangler + D1 API checks for passwordless state and actions, Start Focus to device sync response, duplicate command retry, stale rejection, pause, resume, reset, refresh, and unauthorized device; phase completion exactly once.
- Passed: Edge browser interaction through start, pause, resume, refresh, and reset; desktop and 390px mobile screenshots; no page errors or horizontal overflow.
- Passed: simulator output for Start Focus, offline countdown, reconnect, pause, resume, and reset. Browser checks confirmed manual playback, automatic playback in focus, silence in breaks, and manual playback during breaks. Audio output was checked through browser state, not by listening on physical speakers.
- Passed on live `desk.jerindev.in`: HTTPS page, D1 state read, authenticated device sync, and physical ESP32 heartbeat. A headless Edge browser clicked Start Focus, Pause, Resume, and Reset on the deployed dashboard; the ESP32 serial log applied versions 7–10 in order, and D1 showed `desk-1` applied version 10 with the timer reset to idle.
- Passed after password removal: an HTTP client with no dashboard cookie read `/api/state` and sent a Reset action; the Worker returned idle version 11, and the ESP32 reported it applied version 11. The deployed page returned HTTP 200 without login copy.
- Passed on physical ESP32 after moving HTTPS to a FreeRTOS task: firmware compiled and flashed on COM8, four serial reports showed a maximum OLED redraw gap of 250 ms, and the live D1 device heartbeat was under one second old at applied version 14. The HC-SR04-triggered QR display has not yet been visually confirmed on the OLED.
- Passed on physical ESP32: installed the signed CP2102 serial driver, detected the ESP32-D0WD-V3 on COM8, backed up its 4 MB flash privately, and confirmed the corrected 128×32 OLED test visually with the user. The separate LED test drove GPIO19 and GPIO23 alternately; serial confirmed both outputs. The API firmware was compiled and flashed with the 2.4 GHz network and live device token, and its HTTPS sync passed. Physical buzzer sound and visual LED confirmation still need a user check.
