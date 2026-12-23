# Tasks: The ESP32-S3-ETH on the Carrier v2.0

- [x] T001 Build envs `esp32s3eth`, `esp32s3eth_bench`; `partitions_s3eth.csv`; `BuildTarget.h` (layout, chip, `HEAP_CAPS`)
- [x] T002 BoardLogic: chip in facts, the S3 facts, codes, texts, preset, analog preset, `analogReadableNow`
- [x] T003 FirmwareImage: layout `s3e16`, cross-board refusal
- [x] T004 DriverLogic: `supplyAllowsDrive`, `supplyGated`; MotorDriver `HeldSupply`; RoofControl supply-low fault
- [x] T005 ConfigModel: `validatePins(chip)`, ADC2 / network-mode rule, `ui.statusLedPercent`, pins document per chip
- [x] T006 W5500 path: SPI2, `W5500Spi` hooks and PSRAM bounce, MAC, counted frames, no-address line; no probe on the S3
- [x] T007 ADC2 reads unreadable with the radio on (`senseMillivolts`)
- [x] T008 Status LED: `StatusLed` (pure), `StatusLedDriver`
- [x] T009 `HEAP_CAPS` in the memory guards; PSRAM and Ethernet in the boot log (`BootLog`)
- [x] T010 Bench bring-up (early bench build, Ethernet diagnostics, then removed: research R4)
- [x] T011 Native tests `test_s3_eth_board`; `test_config_pins` updated; fixtures
- [x] T012 Web: types, schema, pins choices, analog preset, status LED field, strings, tests
- [x] T013 Contracts, operations, OpenAPI, settings catalogue, device catalogue, demo core
- [x] T014 CI job `s3eth`; flash budget for both envs
- [x] T015 Constitution 12.5.0; docs; changelog; roadmap; heritage
- [ ] T016 Bench check (owner; the pull request's "Bench check (pending)")
- [ ] T017 UI mockup review (owner, constitution VII): the S3 preset card and the status LED field
