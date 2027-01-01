# Feature Specification: The ESP32-S3-ETH on the Carrier v2.0

**Feature Branch**: `spec/054-esp32-s3-eth` | **Created**: 2026-12-23 | **Constitution**: 12.4.0 -> 12.5.0 (Platform Constraints, I)

## Context

The carrier v2.0 (`docs/hardware/build-and-order.md`) is built around the Waveshare ESP32-S3-ETH:
an ESP32-S3R8 (8 MB octal PSRAM in the package), 16 MB flash (W25Q128) and a W5500 Ethernet chip
on SPI. The firmware so far built only for the classic ESP32 (DevKit, WT32-ETH01; 4 MB, layout
`l2`). The board's pin map and its reasons are in the hardware branch's `pcb-s3eth/PINMAP.md`; the
facts this spec relies on are repeated in research R1.

Two facts of the module shape the port:

- **Only three ADC1 pins reach the header** (GPIO1, 2, 3; GPIO3 a strap). The supply and the Hall
  sensor take GPIO1 and GPIO2; current sense (optional) is on ADC2 (GPIO15, 18), which the WiFi
  driver owns while the radio runs. The constitution's "analog inputs use ADC1 only" can't hold.
- **The IBT-2's inputs go through a 74HCT125 on the 5 V rail.** With the module on its own USB-C
  and the 12 V off, the rail is unpowered; a motor GPIO driven high then feeds U2's input clamp
  through 1 kΩ (PINMAP.md firmware rule 6).

## Goal

The same firmware, built for the S3, runs a roof on the carrier v2.0 with every rule the classic
boards have: the motor pins low from reset, the pin rules, wired Ethernet, OTA, the wiring check,
and the status LED. The classic build is unchanged in behaviour.

## User Scenarios & Testing

### User Story 1 - A new S3 carrier (P1)

The owner flashes the S3 build over the module's USB-C, plugs it into the carrier and the network.

1. The log names the chip, 16 MB flash, 8 MB PSRAM and layout `s3e16`; Ethernet takes an address by
   DHCP; the log names the Ethernet address and MAC.
2. The setup wizard offers **ESP32-S3-ETH + carrier v2** (preselected) and Custom, nothing else; the
   preset saves with two warnings (current sense on ADC2).
3. After the restart the status LED is green (closed) at 10 %.

### User Story 2 - Updates (P1)

1. A firmware for `s3e16` uploads into the other slot and boots; again, back to the first.
2. A classic image (`l2`) uploaded to the S3 is refused ("built for another partition layout"), and
   the S3's image on a classic board likewise.

### User Story 3 - Current sense on ADC2 (P2)

1. In **Auto** with WiFi as a fallback, saving `roof.currentSenseEnabled` on is refused: "Current
   sense on this board's ADC2 pins needs the Ethernet only network mode: ADC2 can't be read while
   WiFi is on".
2. In **Ethernet only** it saves; the current reads normally.
3. If the radio is on anyway (Ethernet failed at boot, so the device fell back to WiFi), the
   current reads as unreadable (`NaN`), and with current sense on, every move is refused
   (`CurrentUnreadable`) until Ethernet works or current sense is turned off.

### User Story 4 - USB power only (P1)

The module runs from its USB-C with the 12 V off. The supply reads near 0 V. Any open, close, jog or
calibration is refused, and the firmware never switches GPIO16, 17 or 38 on from off.

### Edge cases

- The S3 build with a classic board saved (an S3 restored from a classic backup): the pin set is
  refused as for another chip ("This board has another chip than this firmware is built for"); every
  motor pin stays an input; the Pins page offers the S3 preset.
- The status LED's GPIO42 used by a Custom map: the LED is never driven.
- A link with no address (a tagged-only switch port, found on the bench): the log says once a minute
  "Link up, no address yet: N frames sent (F failed), R received; SPI errors E".
- PSRAM: lwIP may put a frame in PSRAM, which the SPI DMA can't read: such a frame is copied to an
  internal DMA buffer first (research R3).

## Requirements

- **FR-001**: A build `esp32s3eth` (`ROOFROOF_S3ETH`, board esp32-s3-devkitc1-n16r8, `qio_opi`,
  console on USB-Serial-JTAG) and `esp32s3eth_bench`; layout `s3e16` (`partitions_s3eth.csv`: app0 /
  app1 4 MB, LittleFS 1 MB, 7 MB unused); the marker names the layout; each build refuses the
  other's image (FirmwareImage `layoutOf`, `OtherLayout`). `BuildTarget.h` fails the build if the
  target and the flag disagree.
- **FR-002**: Board `esp32-s3-eth` (`BoardId::Esp32S3Eth`, `Chip::Esp32S3`) with its facts: GPIO 0-21
  and 26-48; flash 26-32 and octal PSRAM 33-37; USB 19/20; UART0 43/44; W5500 9-14; on-module 4-8 and
  21; straps 0, 3, 45, 46 (refused for every function); ADC1 1-10, ADC2 11-20; no input-only pins; no
  WT32 probe pins. Facts take the chip; a board for the other chip is refused (`WrongChip`) in the
  pin report, the boot decision (nothing driven) and every save.
- **FR-003**: Preset `s3eth-carrier-v2`: RPWM 16, LPWM 38, EN 17, R_IS 15, L_IS 18, supply 1, Hall 2,
  park A 39, park B 40. Analog preset `s3eth-carrier-v2`: the v1.1 dividers, supply offset +0.4 V.
- **FR-004**: Supply and Hall on ADC1 only (`NotAdc1S3`); current sense on ADC1 or ADC2, ADC2 with
  the `Adc2` warning; with current sense on, a pin set with current on ADC2 saves only in the
  Ethernet only network mode (not checked for a new device with no board). An ADC2 read while the
  WiFi radio runs returns unreadable, checked before and after the read.
- **FR-005**: The pins document lists only the running chip's boards, presets and analog presets and
  names the chip (`chip`: `esp32` / `esp32s3`); the web UI offers those only.
- **FR-006**: The W5500 through ESP-IDF's driver on SPI2 (20 MHz, mode 0, input delay 20 ns), INT on
  GPIO10, reset GPIO9, the chip's Ethernet MAC (eFuse); frames the driver writes from non-internal
  memory are copied into an internal DMA-capable buffer first. The S3 build never runs the WT32
  probe; the board in effect defaults to `esp32-s3-eth`.
- **FR-007**: The motor outputs are never switched on from off while the supply reads below
  `roof.minSupplyVolts` or unreadable (all boards; `MotorDriver::apply` returns `HeldSupply`, the
  roof latches the supply-low fault). Off is always allowed; once on, a sag is the existing
  confirmed fault.
- **FR-008**: The RGB status LED (WS2812 on GPIO42, S3 build, board in effect S3, GPIO42 free): green
  closed; blue opening or open; amber closing, stopped, unknown or held (a stand-down or the weather
  hold); red no valid pins; blinking red (0.5 s) a fault or Error. `ui.statusLedPercent` 0-15
  (default 10; 0 off); a lit channel at least 1. Written only on a change.
- **FR-009**: The memory guards (TLS floor, save guards, alert queue, heap status) measure internal
  RAM on the S3 (`HEAP_CAPS`), the byte-addressable heap on the classic build as before. The boot
  log names the PSRAM size and free.
- **FR-010**: Boot log: the Ethernet address and MAC when Ethernet is in use; WiFi's unless Ethernet
  only. A link without an address logs the frame counts once a minute.
- **FR-011**: CI builds `esp32s3eth` (marker, flash budget, LittleFS, artifacts) and
  `esp32s3eth_bench` (bench marker).
- **FR-012**: Docs (wiring, flashing, USB flash, pins, network, configuration, commissioning,
  troubleshooting, build & order), changelog, roadmap, heritage; constitution 12.5.0.

### Field fixes from the first nights on the S3 board (2027-01-01)

Moves 45-62 on the S3 board (firmware 0.1.0+dev.64277ae, `GET /api/diag/moves`).

- **FR-013** (move 58: an automatic close faulted after 21 s, `external`/`watchdog`, "Control step
  101 ms late > 100 ms", position unknown). The control task's priority assumed (spec 003 research
  R1) that only the loop and AsyncTCP share its core; on the S3 the Ethernet MAC's receive task
  (priority 15, no core affinity, polling the W5500 over SPI) and Arduino's network event task (19,
  core 1) outrank it, and every log line it wrote waited on the console (UART0 at 115200 baud and
  the USB-Serial-JTAG, both busy-waited, behind every other task's lines). The task now runs at
  priority 20 (above those, below esp_timer 22 and the IPC tasks 24) and writes no log line: the
  main loop logs its state changes and notices, queued (at most 1 KB) so a slow pass loses none.
  The step-gap limit (the watchdog and spec 002's late step) is 200 ms instead of 100 ms, ten
  steps: a stalled task still has EN low within about 210 ms (about 7 mm at full speed), inside the
  250 ms the over-current and supply checks confirm over. The watchdog's own heartbeat may be
  100 ms old instead of 50 ms (38 ms was seen at rest), still caught inside the step-gap limit. A
  step 60 ms or more after the last with the motor on is logged. A fault still makes the position
  unknown (constitution I).
- **FR-014** (move 46: `noMovement` "measured 0.10 V, limit 0.10 V"). The movement check judges the
  sag at the 0.01 V the fault reports: a sag that reads as `roof.motionSagVolts` counts as
  movement. The other limits keep their comparisons: a timeout, the overrun and the drive budget
  fault once reached (`measured` is the step that reached it), over-current at its limit (a safety
  limit), the supply strictly below its minimum, a late step strictly over its limit.
- **FR-015** (move 47: a close from an unknown position timed out at 174 140 ms, limit 174 139 ms,
  about 3 s short of the closed magnet). The unknown-position timeout (and the blind close and the
  drive budget, which share it) is the whole travel at the slow speed plus 25 % while that speed is
  worked out from the duty (10 % once a calibration run has measured it), plus the margin. At 35 %
  this roof ran at 30 % of its full speed; its limit is now about 215 s (was 174 s).
- **FR-016** (a web Open accepted during the armed close after a restart, then closed again at
  once; constitution 12.7.0). Every Open but the automatic close's is refused while the automatic
  close is armed and the weather reads safe, with "Weather hold: 40 s left. ..." (reason
  `closeArmed`); `roof.weatherHold.clearSeconds` gives the seconds, and the web UI shows the refusal. (A
  pre-emptive "Open: Weather hold" line on the Roof card was built and taken out: the classic
  board's web UI is at its LittleFS limit, SIZE-02, with 15 B to spare.) The log's "Close sequence started: safe" now names the trigger: "weather hold
  (the weather reads safe but hasn't been safe for 60 s: 40 s left)", with ", armed by an attempt
  restored after a restart" when it was. The start-up window's missing reading stays doubt, held
  like any other reason (constitution III, spec 030), so it starts a close only when no reading
  comes within the hold; an attempt restored after a restart re-arms at once (spec 030).
- Move 45 (`external`, measured 1, limit 0) was the park interlock: the fault's text in the status
  and the log, "Park lost during the close: park not confirmed", is unchanged. The move log keeps
  only the kind and the numbers (1 is the "park not confirmed" bit).

## Assumptions decided for the owner

1. **Layout `s3e16`**: 4 MB app slots (room to grow), 1 MB LittleFS, the last 7 MB unallocated (a
   later spec can use them without moving the app slots).
2. **Board definition** esp32-s3-devkitc1-n16r8 with `qio_opi` (16 MB QIO flash, octal PSRAM), the
   console on the native USB-Serial-JTAG (the carrier's UART header remains for a serial adapter).
3. **ADC2 current sense only in Ethernet only mode**, and unreadable whenever the radio is on
   (rather than refusing ADC2 pins outright: current sense is optional and the carrier wires it).
4. **The supply gate applies only to switching on from off**, on every board. A sag mid-move stays
   the confirmed supply-low fault (spec 040's sag rules unchanged). Every board already refused a
   move with the supply low (`readinessRefusal`); the gate is a second guard, in the one module that
   sets the outputs.
5. **Status LED mapping** as PINMAP.md suggests, with green = closed (whatever the mount's park: the
   LED shows the roof), amber also for unknown and stopped part-way; default 10 %, cap 15 %.
6. **`roof.currentAmpsPerVolt` keeps its global default 8.5**; the docs give 1.13 (stock IBT-2) and
   9.6 (R27/R28 fitted) for the carrier v2. A per-preset default would change a setting's meaning
   with the board.
7. **Analog preset supply offset 0.4 V** (the 1N5822's 0.35-0.45 V); trim on the bench.
8. **UI**: the S3 preset and the status LED field use the existing controls (choice cards, a number
   field on Settings → Device). Owner mockup review pending (constitution VII).
9. **W5500 on its INT line** (GPIO10): polling was tried during bring-up while the cause of a missing
   address was unknown; the cause was the switch port (research R4), and INT was never shown at
   fault. The driver also checks the INT line once a second.
10. **lwIP frames in PSRAM are copied** to internal memory before the SPI DMA (research R3), rather
    than keeping lwIP out of PSRAM (`SPIRAM_TRY_ALLOCATE_WIFI_LWIP` stays on, saving internal RAM).
11. **No W5500 probe**: the S3 build assumes the ESP32-S3-ETH (the only S3 board RoofRoof supports);
    the board in effect is `esp32-s3-eth` with no board chosen, and Ethernet's start fails visibly
    (`phyFound` false) without a W5500.

## Constitution rules relied on

- I: the pins in effect, nothing driven with an invalid set (now including another chip's board),
  EN low first; new rule (12.5.0) for the supply. Not relaxed. FR-013 keeps "a missed control-loop
  deadline stops the motor"; the deadline's value (spec 002) is 200 ms.
- III (12.7.0): FR-016 refuses a person's Open while the automatic close is armed; stricter, not relaxed.
- Platform Constraints (12.5.0): two builds, two layouts, the S3 column, ADC2 for current sense.
- V: the rules are pure (`lib/BoardLogic`, `lib/DriverLogic`, `lib/RoofIoLogic/StatusLed`,
  `lib/FirmwareImage`) and native-tested.
- VI: both images fit their slots (classic 93.4 %, S3 40.6 % after the fix-054 field fixes); guards on internal RAM on the S3.
- IX: the docs in the same PR.

## Tests

`test_s3_eth_board` (19): the preset's pins; valid on the S3 with only the two ADC2 warnings; the
chip check both ways (report and boot); every reserved S3 pin refused with its code; the analog
rules; no probe pins; the classic facts unchanged; an invalid S3 map holds 16/17/38 as inputs; names;
the analog preset; `analogReadableNow`; the supply gate; the status LED's codes and colours (cap,
minimum, blink); the layouts and cross-board refusal (and a bench S3 image); the save's chip and ADC2
checks; `ui.statusLedPercent`'s range; the pins document per chip. Updated: `test_config_pins`.
Web: `pinsViewS3.test.ts` (chip, choices, presets, Custom's board, Ethernet, schema ranges).

## Owner checks (pending)

The bench checks are listed in the pull request ("Bench check (pending)") and in
`docs/hardware/commissioning.md`, "The ESP32-S3-ETH on the carrier v2.0".
