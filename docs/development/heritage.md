# Heritage

RoofRoof started as a copy of [SQMeter](https://github.com/DeanJ87/SQMeter), the author's own MIT-licensed ESP32 sky quality meter, taken whole at SQMeter commit `877208b` (RoofRoof's first import commit, `565083b`, "Import SQMeter 877208b") and then stripped back to a platform: WiFi, web server, settings, alerts, Alpaca, MQTT, firmware update, tooling and the web UI shell. This page records what came across, what changed and what was removed, so a fix made in one project can be carried to the other.

Everything below is measured against that import commit: `git diff --stat 565083b..HEAD` and `git log 565083b..HEAD`.

!!! note "Spec numbers"
    RoofRoof has its own specs, 001 to 012 (see `specs/001-platform-bootstrap/plan.md`). Comments that point at SQMeter's specs say "SQMeter spec NNN" so the two numberings are not confused.

## Naming: `namespace SQM` and `SQM_*` stay

The C++ namespace `SQM` and the `SQM_*` build macros (for example `SQM_LAYOUT_ID`) keep their SQMeter names on purpose. Renaming them would touch almost every firmware file and make `git diff` against upstream SQMeter unreadable, which defeats the point of keeping the two projects close enough to share fixes. They are internal names, never shown to a user. Everything a user or another program sees is RoofRoof's: the product name, the firmware marker (`product=roofroof`), the backup file key (`roofroofBackup`), the Alpaca manufacturer, the hotspot and the docs.

## Upstream candidates

Changes that fix or generalise something SQMeter also has, and could be offered back.

| Change | Where | Why it is worth upstreaming |
|---|---|---|
| Firmware upload checks the password before writing | `src/WebServerUpdates.cpp` (`setupOTA`, `requestAuthorised`) | SQMeter checked auth only after the image was written to flash, so an unauthenticated upload was installed and took effect at the next restart. RoofRoof checks on the first upload chunk, before anything is erased or written, and the done handler answers 401. A security fix. |
| `product` field in the firmware marker | `lib/FirmwareImage`, `src/FirmwareMarker.cpp`, `test/test_firmware_image` | Lets a device refuse an image built for another product, not only another layout or build. Contract: `specs/001-platform-bootstrap/contracts/firmware-marker.md`. |
| Generic Alpaca device list | `lib/AlpacaLogic` (`Alpaca::DeviceInfo`, `Backend::devices()`, `MAX_DEVICES`) | SQMeter hard-codes its two devices (ObservingConditions and SafetyMonitor) in the router. A list the backend supplies serves any device type and also covers the zero-device case. |
| Home Assistant MQTT discovery | `lib/HaDiscovery`, `test/test_ha_discovery` | New, small, pure logic with native tests; entities are a table, so any device can add rows. |
| Heap-safe replies | `lib/HeapSafe`, `src/WebReply.cpp`, `include/WebReply.h`, `tools/firmware/test_heap_audit.py` (spec 031) | SQMeter builds its replies the way RoofRoof did before spec 031 (`serializeJson` into a doubling `std::string`, then a `String` copy; WebSocket text from a string) and also has no C++ exceptions, so a fragmented heap aborts it the same way. The piece buffer, the sectioned writer, the streamed MQTT publish and the memory guard port as they are. |
| Allocation-free alert channel check | `lib/SettingsDeps` (`Deps::alertChannels`), `src/WebServerStatus.cpp` (`channelBlocks`), `test/test_alert_heap` (spec 035) | SQMeter's alert dispatcher asks the same settings dependencies per send, so it builds the whole entry list on the heap for every alert. Port `alertChannels` and the running-path rule in `test_heap_audit.py`. |

## Firmware

SQMeter paths are the same as RoofRoof's unless a different path is shown. "Comments only" means the code is untouched and only comments changed (the sweep that made SQMeter spec numbers explicit).

### `src/` and `include/`

| Module | SQMeter path | State | Upstream candidate |
|---|---|---|---|
| `main.cpp` | `src/main.cpp` | Changed: sensor, display, BLE, battery and update-check setup and tasks removed; the motor driver is held off first thing in `setup()`, since spec 023 straight after the saved settings (which hold the pins) are read; NTP and command-line OTA start once any network is up | No |
| `WebServer.cpp`, `WebServer.h` | same | Changed: sensor, safety, display, language and release routes removed; restarts, uploads, settings saves and WiFi changes go through `PlatformGuard` (spec 010) | No |
| `WebServerAlpaca.cpp` | same | Changed: serves the generic device list with the roof's Dome (spec 006), commanded through `RoofControl` | With `lib/AlpacaLogic` |
| `WebServerApi.cpp`, `WebServerStatus.cpp`, `WebServerLive.cpp` | same | Changed: sensor and safety documents removed; `/ws/status` only. Spec 021: `GET /api/config` sends `X-Config-Revision`; a save is checked field by field against it (`lib/ConfigModel` `ConfigSave`) and merged onto the live settings under the save lock, as the WiFi setup save is | Yes (the stale-save check) |
| `WebServerAlerts.cpp` | same | Changed: battery and sensor events removed | No |
| `WebServerUpdates.cpp` | same | Changed: GitHub release check removed; upload auth moved before the flash write | Yes (auth fix) |
| `WebServerBackup.cpp`, `WebServerShared.h` | same | Changed: small edits for the removed settings | No |
| `ConfigStore.cpp` | same | Changed: removed settings dropped from load and save | No |
| `TimeManager.cpp/.h` | same | Changed: NTP only, GPS time removed | No |
| `MQTTClient.cpp/.h` | same | Changed: client id is `RoofRoof-%06lX` (was `SQMeter-%06lX`); buffer comment updated; `watch()` subscribes to other devices' topics (SQMeter's safety topics, spec 004), with one callback dispatching commands and watched topics; `updateConfig()` only hands the settings over and `handle()` applies them on the main loop, with the client's limits set again when MQTT is switched on (spec 010); several command subtopics, each handler told whether the message was retained, read from PubSubClient 2.8.0's receive buffer (`RoofIo::Mqtt::deliveryOf`, spec 008; the library is pinned for it) | Yes: settings applied on the loop; several command topics and the retained flag |
| `FirmwareMarker.cpp/.h`, `BuildTarget.h` | same | Changed: marker carries `product=roofroof`; one build, no `ble` or `s3` variants | Yes (product field) |
| `RootCertificates.cpp`, `AlertRootCA.h` | same | Changed: GitHub root dropped; alert-service roots kept | No |
| `WiFiManager.cpp/.h` | same | Changed: the setup hotspot `AP_SSID` is `RoofRoof-Setup` (was `SQM-Setup`). Spec 023 diverges from SQMeter here: on a board with Ethernet it follows a network plan (`lib/BoardLogic` `NetworkPlan`): the radio off in Ethernet only, a saved network as a fallback in Auto, and the hotspot only when no network was joined since boot; "connected" means WiFi or Ethernet. A fix to SQMeter's WiFiManager needs checking against this before it is carried over | No |
| `DualStackClient.cpp/.h` | same | Changed: an optional write budget (`setWriteBudget`), used by the MQTT client, so a write to a half-open link gives up after 250 ms while the roof is busy (1 s at rest) and closes the connection instead of waiting up to 10 s, and, with the budget set, its own non-blocking read buffer so the MQTT client never waits for the rest of a message while the roof is busy (spec 008) | Yes |
| `TlsLock`, `HeapTrace`, `Logger`, `BackupCryptoMbed` | same | Unchanged (code), comments only | No |
| `Ipv6Network`, `AlertDispatcher` | same | Changed (spec 023): "the network is up" and the device's own IPv6 addresses include Ethernet (`NetState`) | No |
| `version.h` | `include/version.h` | Changed: `FIRMWARE_NAME` is "RoofRoof"; version reset to 0.1.0 | No |
| `MotorDriver.cpp/.h` | none | New: the only code that writes the IBT-2 motor driver pins (PWM and the watchdog's EN trip from spec 003). Spec 023: the pins in effect come from the settings (the fixed `RoofPins.h` map is gone), and it reads EN back for the wiring check | No |
| `PinSetup`, `EthernetLink`, `EthernetProbe`, `NetState`, `WiringRun`, `WebServerPins.cpp` | none | New (spec 023): the boot's pin decision and the WT32-ETH01 probe, the LAN8720 over ESP-IDF's Ethernet driver, "any network up", the wiring check run on the main loop, and the `/api/pins` routes | No |
| `RoofControl.h`, `RoofControl.cpp`, `RoofControlTask.cpp`, `RoofLocked.h`, `RoofFaultStore.cpp/.h`, `WebServerRoof.cpp` | none | New (spec 003): the roof's control task, watchdog, inputs, stored fault, REST commands and status section | No |
| `SafetyPoller.cpp/.h`, `SafetyInputs.cpp/.h` | none | New (spec 004): polls SQMeter and N.I.N.A. on their own task; keeps the weather verdict and park result. Spec 020: also reads SQMeter's location (`GET /api/status`, `sky`) on the same task, and a filter-as-you-read JSON fetch shared with the copy from SQMeter (`src/WebServerSite.cpp`) | No |

### `lib/`

| Library | SQMeter path | State | Upstream candidate |
|---|---|---|---|
| AlertLogic | `lib/AlertLogic` | Changed: battery and sun-position alerts removed; schedule and engine kept; the roof's ten alert types (two critical; three about daylight), their inputs and rising-edge trackers in `src/RoofEvents.cpp`, and the announced-before-reset bits added (specs 005, 007, 013) | No |
| AlpacaLogic | `lib/AlpacaLogic` | Changed: generic device list in the router; observing-conditions mapper and safety evaluator removed; discovery, client watch and connection memory kept; the shared envelope moved to `src/RouterInternal.h`; the Dome (`AlpacaDome.h`, `src/AlpacaDome.cpp`, spec 006) and `ALPACA_ERR_INVALID_OPERATION` added | Yes (device list) |
| CaptiveDns | `lib/CaptiveDns` | Unchanged (code) | No |
| ConfigBackup | `lib/ConfigBackup` | Changed: backup key is `roofroofBackup`; removed settings dropped from the preview and rules | No |
| ConfigModel | `lib/ConfigModel` | Changed: sensor, display, battery, language and board-profile settings removed; `pins` and `network.mode` added and `safety.rainContact` removed (spec 023); the roof's motion settings added (spec 002); the roof's alert events added, and the settings documents enlarged to hold them (spec 007); `daylight.*` added, and `location.set`, `location.latitude` and `location.longitude` kept under SQMeter's names (without `showSunMoon`) (spec 013); `location.source` and the device-owned `location.sqmeter.{gps,savedAt}` added, with a `library.json` declaring ArduinoJson so libraries that include `Config.h` build alone (spec 020: the location follows the SQMeter at the same site, whose `sky.locationSource` names the same choice) | No |
| ConnectionBudget | `lib/ConnectionBudget` | Changed: one live endpoint fewer; one live schedule for both streams (spec 028: 2 s at rest, 500 ms while the roof moves) | No |
| DeviceCore | `lib/DeviceCore` | Changed: sky, safety, battery, BLE and display sections removed; alerts and status kept; the roof's event settings, test samples and the critical alerts' finishing (level floor, wording that keeps the reason) added (spec 007) | No |
| FirmwareImage | `lib/FirmwareImage` | Changed: product field in the marker and scanner, RoofRoof's own magic; a second build kind, `bench`, that a standard board refuses (spec 011) | Yes |
| NetAddress | `lib/NetAddress` | Unchanged (code) | No |
| SettingsDeps | `lib/SettingsDeps` | Changed: catalogue cut to the settings that remain | No |
| DriverLogic | none | New: what the motor driver's inputs must be for each command; what may reach the pins (all low in the bench build, spec 011) | No |
| RoofPlantLogic | none | New (spec 011): the simulated roof (motor, magnets, Hall, current, supply) for the native tests, the Alpaca simulator, the demo and bench mode, and the bench build's supply guard | No |
| RoofLogic | none | New: the roof's state machine, speed profile, timeouts, motion faults and fault latch (spec 002) | No |
| HaDiscovery | none | New: Home Assistant MQTT discovery entities; spec 008 adds the roof's cover, sensors and fault sensor, read from one retained state document with templates, and entity fields for units, classes and diagnostics | Yes |
| NinaLogic | none | New (spec 004): N.I.N.A. Advanced API requests and replies behind an interface (v2) | No |
| SafetyInputLogic | none | New (spec 004): SQMeter reply parsing, the weather verdict and the park rule | No |
| DaylightLogic | `lib/AlertLogic` (`SunPosition.h`, `SunPosition.cpp` only) | `SunPosition.h` and `SunPosition.cpp` copied unchanged from SQMeter `877208b`; `Daylight.h` and `Daylight.cpp` new (spec 013): the daylight state with its 0.5° band, the unknown inputs, the texts and the mode names | No |
| BoardLogic | none (after SQMeter's `lib/ConfigModel/include/BoardProfile.h`) | New (spec 023): the board presets, the pin rules (`Board::Facts` keeps SQMeter's idea of a board profile as data: valid GPIOs as a bit mask, the ADC1 range, a board's reserved pins), the wiring check's verdicts, the MDIO probe frames and the network plan. SQMeter picks its board at compile time; RoofRoof picks it at boot from a setting, with one image for the classic ESP32's two boards, and a second build for the ESP32-S3-ETH (spec 054), whose chip the facts carry | No |
| RoofIoLogic | none | New (spec 003): the roof hardware layer's decisions: reading scaling, switch inputs, watchdog rule, stored fault record, park and weather gates, settings-save guard, wording, status section | No |

### `test/`

The native tests follow their libraries. Changed: `test_alert_*`, `test_alpaca_*`, `test_config_*`, `test_connection_budget`, `test_device_core`, `test_firmware_image`, `test_settings_deps`. Unchanged apart from comments: `test_backup_crypto`, `test_captive_*`, `test_net_address`. New: `test_driver_logic`, `test_ha_discovery`, and (spec 004) `test_nina`, `test_safety_input_logic`, `test_sqmeter_source`, `test_safety_settings`, `test_park_logic`, `test_config_safety`, and (spec 002) `test_roof_profile`, `test_roof_logic`, `test_roof_faults`, `test_roof_timing`, `test_roof_properties` with their simulated roof in `test/roof_sim` (since spec 011 a wrapper around `lib/RoofPlantLogic`), and (spec 003) `test_roof_io`, `test_roof_gates`, `test_roof_status`, `test_roof_check`, and (spec 006) `test_alpaca_dome`, `test_dome_bridge`, `test_dome_close`, and (spec 011) `test_roof_plant`, `test_bench_mode`. Their shared fixtures in `test/fixtures` were cut down to the remaining settings.

## Web UI

The web UI is Preact, Vite and TypeScript with plain CSS (no Tailwind), and keeps SQMeter's design system and tests. The rename to RoofRoof is done.

| Area | SQMeter path | State | Upstream candidate |
|---|---|---|---|
| Dashboard shell, device and status cards | `web/src/dashboard`, `web/src/components/dashboard` | Changed: sky, weather, battery, fault and sun/moon cards removed | No |
| Settings (Alerts, Network, Time, Device tabs, backup card) | `web/src/components/settings` | Changed: Sensors, Safety, Battery, Display and Language tabs and cards removed | No |
| Alpaca, System, Updates pages | `web/src/components` | Changed: no release check; upload only | No |
| Settings dependency logic and links | `web/src/lib/settingsDep*.ts` | Changed: follows the cut catalogue | No |
| Layout, UI kit, toasts, WiFi setup | `web/src/components` | Changed: the UI kit gains the onboarding set (modal, choice cards, speech bubble, mascot; spec 018) and its icons move to `icons.tsx`; the layout makes the page inert behind a modal; the "?" tip moves to `InfoTip.tsx` and shows in the top layer, and secondary text takes one set of tokens (spec 028) | Yes (the tip and the tokens) |
| Live stream hook | `web/src/hooks/useWebSocket.ts` | Changed (spec 028): only readings from the current connection, connecting or reconnecting, a quiet socket closed after 5 s, a 1 s first retry and an immediate reconnect when the page comes back; `useQuiet` removed | Yes |
| i18n | `web/src/i18n` | Changed: English only; the 13 other language packs and loader removed | No |
| Browser demo and its panel | `web/src/demo` | Changed: runs the firmware core built as `rr-core` (was `sqm-core`); sensor panel, conditions, presets and imaging app removed | No |
| Mocks, types, validation, test helpers | `web/src/mocks`, `types`, `validation`, `test` | Changed: sensor, battery and display types and schemas removed | No |
| Playwright and unit tests | `web/tests`, `web/src/**/__tests__` | Changed: follow the above; language tests removed | No |
| Clock helper | `web/src/lib/clock.ts` | New | No |

## Docs, brand and CI

| Area | SQMeter path | State | Upstream candidate |
|---|---|---|---|
| Docs site, mkdocs config and theme | `docs/`, `mkdocs.yml`, `overrides/` | Changed: pages for removed features deleted; user guide, API and development pages edited; stylesheet renamed `sqmeter.css` to `roofroof.css` | No |
| Hardware docs | `docs/hardware` | Replaced: SQMeter's eight pages (BOM, PCB, enclosure, RG-15, wind and so on) by one wiring page (both boards since spec 023) | No |
| Brand kit | `brand/` | Changed: RoofRoof mark, tokens and social images replace SQMeter's | No |
| CI workflows | `.github/workflows` | Changed: language-pack jobs removed; build, docs, quality and diagram checks kept; the conformance job back in spec 006, for the Dome | No |
| API contracts | `specs/001-platform-bootstrap/contracts` | New: JSON Schemas for RoofRoof's documents, generated by `tools/contracts` | No |

## Tools

| Tool | SQMeter path | State | Upstream candidate |
|---|---|---|---|
| `tools/quality` (coding-standard gate) | same | Changed: paths and baseline | No |
| `tools/settings-deps`, `tools/ui`, `tools/dashboard`, `tools/docs`, `tools/api`, `tools/soak`, `tools/config-releases` | same | Changed: follow the cut catalogue, routes and docs; logic unchanged | No |
| `tools/firmware` (flash budget, USB package) | same | Changed: one build target | No |
| `tools/release` (changelog, notes) | same | Changed: RoofRoof repository and banner | No |
| `tools/demo-core` | same | Changed: emulated device reworked for RoofRoof; sensor feed removed; builds `rr-core` | No |
| `tools/alpaca-sim` | same | Changed: serves the Dome, driven by the roof logic and the native tests' simulated roof (spec 006); `unsafe` and `unparked` options | No |
| `tools/i18n` | same | Changed: translation, pack-building and review tooling removed; checker kept | No |
| `tools/brand` | same | Changed: `build.mjs` added | No |
| `tools/contract-check.py` | same | Changed: checks against RoofRoof's schemas | No |
| `tools/contracts` | none | New: schema generator | No |

## Removed

| Module or feature | SQMeter location |
|---|---|
| Light, sky temperature, humidity and pressure sensors (TSL2591, MLX90614, BME280) | `src/sensors`, `lib/SkyLogic`, `lib/SensorTypes` |
| RG-15 rain sensor and rain logic | `src/sensors`, `lib/RainLogic` |
| Wind sensor and aggregation | `src/sensors`, `lib/WindLogic` |
| GPS time and position | `src/sensors/GPSSensor.cpp` |
| Readings document and cloud, dew point and sky quality calculations | `lib/Readings`, `lib/SkyLogic` |
| ASCOM ObservingConditions device and SafetyMonitor evaluator | `lib/AlpacaLogic` |
| Safety monitor and its history | `src/SafetyHistory.cpp`, `lib/SafetyHistoryLogic`, `lib/DeviceCore` |
| Battery gauge, charger and power management | `src/PowerManager.cpp`, `lib/BatteryLogic` |
| Bluetooth LE service and phone alarm | `src/BleService.cpp`, `lib/BleLogic` |
| OLED display | `src/OledDisplay.cpp`, `lib/DisplayLogic` |
| Language packs (13 languages) and their tooling | `src/LanguagePack.cpp`, `lib/LanguageLogic`, `web/src/i18n/locales`, `tools/i18n` |
| GitHub update check and release logic | `src/OtaUpdater.cpp`, `lib/ReleaseLogic`, `lib/ReleaseUrls` |
| Sun position and darkness rules for alerts | `lib/AlertLogic/src/SunPosition.cpp` (came back for the daylight failsafe, spec 013: see `lib/DaylightLogic`) |
| Board profiles and ESP32-S3 builds | `include/BoardFeatures.h`, `lib/ConfigModel/include/BoardProfile.h` (the board profile's idea came back as `lib/BoardLogic`, spec 023) |
| Sky and weather dashboard cards, night chart, sun and moon card | `web/src/components` |
| Demo panel's sensor inputs, conditions and imaging app | `web/src/demo` |
| Hardware docs for the sky meter, indi-allsky guide, sky quality reference | `docs/hardware`, `docs/user-guide`, `docs/reference` |
