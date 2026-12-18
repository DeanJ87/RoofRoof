---
description: "Build your own RoofRoof controller: order the carrier board v2.0 (Waveshare ESP32-S3-ETH, 100 x 90 mm, all through-hole) from JLCPCB with the Gerber zip, buy the parts and modules, print the drive box, and the tools you need."
---

# Build & order

This page is the shopping and ordering list for a RoofRoof controller built on the **carrier board v2.0**: a
100 x 90 mm, 2-layer board that a [Waveshare ESP32-S3-ETH](https://www.waveshare.com/esp32-s3-eth.htm) plugs into.
Every part is through-hole and hand-soldered (the one exception, the WS2812B status LED, has large hand-solder pads).
The board carries the 12 V input protection (PTC fuse, TVS, reverse-polarity MOSFET), a 5 V switching regulator,
a 5 V buffer for the IBT-2's control lines with pull-downs that hold the motor off from power-up, and the
conditioning for the Hall sensor, the 12 V supply sense, the current sense and the park switches, on JST-XH and
pluggable-terminal connectors.

!!! warning "Firmware for the v2.0 board is not released yet"
    The current firmware builds for the classic ESP32 only: an [ESP32 DevKit or a WT32-ETH01 on the carrier v1](wiring.md).
    Support for the ESP32-S3-ETH and the v2.0 board's pin preset is a separate, upcoming change. You can order and
    build the board now, but don't wire it to a roof until a release lists it.

!!! info "Links on this page"
    The shop links on this page are plain links: none of them is an affiliate link, and nobody is paid when you use
    them. If that ever changes, this note will say so.

## Downloads

| File | What it is |
|---|---|
| [RoofRoof-Carrier-S3ETH-v2.0-gerbers.zip](files/RoofRoof-Carrier-S3ETH-v2.0-gerbers.zip) | Gerbers and drill files. This zip is what you upload to the board maker |
| [RoofRoof-Carrier-S3ETH-v2.0-hand-bom.csv](files/RoofRoof-Carrier-S3ETH-v2.0-hand-bom.csv) | The hand-assembly bill of materials: every part with its references, value, a manufacturer part number, quantity on the board and a quantity to buy (with spares), plus the off-board parts and tools |
| [RoofRoof-Carrier-S3ETH-v2.0-schematic.pdf](files/RoofRoof-Carrier-S3ETH-v2.0-schematic.pdf) | The schematic |

## 1. Order the board (JLCPCB)

Any PCB maker will do; these are the steps for [JLCPCB](https://jlcpcb.com/).

1. Download the [Gerber zip](files/RoofRoof-Carrier-S3ETH-v2.0-gerbers.zip). Don't unzip it.
2. On jlcpcb.com, choose **Order now** and **Add Gerber file**, and upload the zip. The preview should show a
   100 x 90 mm, 2-layer board.
3. Check or set:
    - **Base material:** FR-4
    - **Layers:** 2
    - **Dimensions:** 100 x 90 mm (filled in from the Gerbers)
    - **PCB qty:** 5 (the minimum)
    - **PCB thickness:** 1.6 mm
    - **PCB colour:** any (colour can change the build time and price a little)
    - **Surface finish:** HASL lead-free is fine (HASL with lead or ENIG also work)
    - **Outer copper weight:** 1 oz
    - Leave the rest at the defaults.
4. Leave **PCB Assembly** off: the board is built by hand from the parts below.
5. Save to cart and check out.

## 2. Buy the parts

### Board parts

**Mouser basket:** [open the shared RoofRoof basket](MOUSER_BASKET_URL_ROOFROOF) (every board part from the
[hand BOM](files/RoofRoof-Carrier-S3ETH-v2.0-hand-bom.csv), in the "qty to buy" quantities, with a few spares).

The generic parts don't have to come from Mouser: **resistors** (1/4 W, 1 % metal film), **ceramic capacitors**
(X7R, 5.08 mm leads), **JST-XH headers, housings and crimps**, and **2.54 mm female headers** are the same from any
supplier. Match the value, rating and lead pitch in the BOM. The parts worth buying exactly as listed are the
regulator (RECOM R-78E5.0-1.0), the buffer (74HCT125, an **HCT** part), the reverse-polarity MOSFET (Q1, or a
drop-in that meets the limits in its BOM line), the PTC fuses, the TVS diode and the WS2812B-B/W LED.

### Modules and parts bought separately

These aren't on the board and aren't in the basket:

| Part | Notes |
|---|---|
| **Waveshare ESP32-S3-ETH** (SKU 28972) | The controller module: ESP32-S3 with 8 MB PSRAM, 16 MB flash and W5500 Ethernet. It plugs into the board's two 1x20 sockets (two 1x20 male headers usually come with it). No PoE module needed |
| **IBT-2 (BTS7960) motor driver** | The H-bridge for the motor. Its 2x4 control header is desoldered and an 8-wire cable soldered in (see [Assembly notes](#assembly-notes)) |
| **12 V supply** | For example a Mean Well LRS-150-12. The board takes 7-28 V; the motor sets the current you need |
| **SS49E linear Hall sensor** and magnets | Roof position. Wiring and the divider: [Wiring](wiring.md#hall-sensor-ss49e) |
| **5840-31ZY 12 V worm-gear motor** | The roof drive (pick the gear ratio for your roof) |
| Park switches | Closed = parked, two of them (A and B), wired to the board's park inputs |
| 1000 µF 25 V low-ESR electrolytic | Across the IBT-2's B+/B- screws (in the hand BOM's off-board list) |
| Cable and wire | 26 AWG stranded hook-up wire, 18 AWG for 12 V and the IBT-2 star return, 3-core shielded cable for the Hall run (all in the hand BOM) |

## 3. Print the drive box

The 3D-printed drive box is on Printables:
[RoofRoof roll-off observatory roof drive box](https://www.printables.com/model/1964158-roofroof-roll-off-observatory-roof-drive-box-motor).
It holds the 5840-31ZY motor, the IBT-2 and the carrier board: a body, lid, hood, a lid gasket (printed TPU or a 3 mm
silicone cord) and a tray that takes the carrier and the IBT-2 on M3 heat-set inserts, with an M20 gland for the
network cable and a GX12 socket for the 12 V. Print it in PETG or ASA, not PLA.

## 4. Tools

- Soldering iron with a chisel tip (the TO-220 and DO-201 leads need heat), solder, flux.
- Desoldering pump or wick, to take the IBT-2's 2x4 header off.
- A **JST-XH crimper** for 2.5 mm pitch, 26-22 AWG contacts, for example an **IWISS SN-01BM** or Engineer PA-09.
  Or skip crimping: buy **pre-crimped JST-XH leads** (wires with the contacts already on) and push them into the
  housings.
- Heat gun for heat-shrink, flush cutters, wire strippers.
- A multimeter (the commissioning checks use one).
- Optional: acrylic conformal coating (for example MG Chemicals 419D) and masking tape, for a board that lives in a
  damp roof box.

## Assembly notes

- **Lowest parts first:** resistors and diodes, then the ceramic capacitors, the DIP-14 socket for U2, the
  connectors and sockets, the electrolytics, the regulator, and Q1 last. Mind the polarity of the diodes, the
  electrolytics, the LED and the TO-220 (the silkscreen shows Q1's G-D-S and the regulator's IN-GND-OUT).
- **U2 goes in a socket** and is plugged in after soldering, pin 1 notch to the left. The ESP32-S3-ETH plugs into its
  two sockets RJ45 up; a cable tie through the two slots over the RJ45 end stops an Ethernet plug from rocking it.
- **The IBT-2 cable** is 8 separate 26 AWG wires: a JST XHP-8 housing at the board end (pins 1-8 = RPWM, LPWM, R_EN,
  L_EN, R_IS, L_IS, VCC, GND, straight through), **soldered** into the IBT-2's control holes at the other end after
  its 2x4 header is desoldered, each joint heat-shrunk and the bundle cable-tied to the IBT-2 for strain relief. A
  single-row XH housing can't sit on the IBT-2's 2x4 grid and Dupont plugs don't latch. Check your IBT-2's own pin
  labels (batches differ) and ring out all 8 wires before first power.
- **Ground as a star:** the IBT-2's B- and the board's 12 V GND each go on their own wire to the supply's negative
  terminal. Never return motor current through the IBT-2 cable.
- **Mount the board** on four M3 x 10 brass (not nylon) standoffs.
- **Conformal coating** (optional): coat both sides except the connectors, the module and U2 sockets, the test
  points and the cable-tie slots; mask those first and let it cure before plugging the module and U2 in.

## Then

Wire it up and bring it into service with the existing guides:

1. [Wiring](wiring.md): pin rules, the EN pull-down, the voltage dividers and the Hall sensor.
2. [Quick bench test](quick-bench-test.md): the board, the IBT-2 and the motor on the bench before the Hall exists.
3. [Commissioning guide](commissioning.md) and its [printable checklist](commissioning-checklist.md).
4. [Calibration](calibration.md).
