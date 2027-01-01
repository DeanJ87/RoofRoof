# Plan: The ESP32-S3-ETH on the Carrier v2.0

**Spec**: [spec.md](spec.md) | **Research**: [research.md](research.md) | **Constitution**: 12.5.0 (I, V, VI, IX, Platform Constraints)

## Approach

1. **The build** (`platformio.ini`): `esp32s3eth` extends `esp32dev` (same flags, sdkconfig and
   scripts) with the S3 board, `qio_opi`, 16 MB, `partitions_s3eth.csv`, `-DROOFROOF_S3ETH=1
   -DBOARD_HAS_PSRAM` and the USB-CDC console; `esp32s3eth_bench` adds `-DROOFROOF_BENCH=1`.
   `include/BuildTarget.h` picks the layout id and the chip, and fails a mismatched build.
2. **The rules** (pure, `lib/BoardLogic`): the chip in `Facts`; the S3's masks (`s3EthFacts`); new
   codes `WrongChip`, `Usb`, `OnBoard`, `StrapS3`, `NotAdc1S3` and the warning `Adc2`; the preset and
   the analog preset; `analogReadableNow`. `lib/FirmwareImage`: the `s3e16` layout.
   `lib/DriverLogic`: `supplyAllowsDrive`, `supplyGated`. `lib/RoofIoLogic/StatusLed`: codes and colours.
3. **Settings** (`lib/ConfigModel`): `validatePins(..., chip)` (strict saves check the pins against
   their own board's chip; the save route against the build's), the ADC2 / network-mode rule,
   `ui.statusLedPercent`; the pins document per chip with `chip`.
4. **The firmware** (`src/`): the W5500 path in `EthernetLink` (SPI2, our SPI hooks in `W5500Spi`
   with the PSRAM bounce buffer, counted frames, the once-a-minute no-address line); no probe on the
   S3 (`EthernetProbe`, `PinSetup`, `WiringRun`); ADC2 reads through `senseMillivolts` (unreadable
   with the radio on); `MotorDriver` holds outputs off without the supply (`HeldSupply` → supply-low
   fault); `StatusLedDriver`; `BootLog`; `HEAP_CAPS` in the memory guards.
5. **Web**: types, Zod enums and range, the chip-aware preset choices and Custom boards, the analog
   preset card, the status LED field on Settings → Device (S3 only), strings.
6. **Contracts and tools**: schemas (enums, `ui.statusLedPercent`), `operations.json` (`chip`, enums),
   OpenAPI, settings catalogue, ranges fixture, device-message catalogue, demo core, flash budget
   (both envs), CI job `s3eth`.
7. **Docs, changelog, roadmap, heritage, constitution 12.5.0.**

## Budgets

| What | Change |
|---|---|
| Classic image (`esp32dev`) | about +5 KB (S3 rule texts and tables, supply gate, ADC2 guard, boot log): 93.2 % of the 1.75 MB slot locally (CI records the exact size; warns above 90 %, fails above 95 %) |
| S3 image (`esp32s3eth`) | 40.5 % of the 4 MB slot |
| Static RAM (classic) | a few bytes (the supply flag) |
| S3 internal RAM | the W5500 bounce buffer 1,600 B (DMA-capable, allocated once) |
| Settings | one byte (`ui.statusLedPercent`) |
| Web UI | a few strings, one field |

## Bench note for the owner

See the pull request's "Bench check (pending)" list; the same steps are in
`docs/hardware/commissioning.md`, "The ESP32-S3-ETH on the carrier v2.0".

## Complexity Tracking

None. Platform Constraints are expanded (a second build, ADC2 for current sense) and Principle I
gains a rule (MINOR). Nothing in I-III is relaxed.
