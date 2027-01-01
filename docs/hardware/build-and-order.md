---
description: "Build your own RoofRoof controller: order the carrier board v2.0 (Waveshare ESP32-S3-ETH, 100 x 90 mm, through-hole) from JLCPCB with the Gerber zip, buy the parts from the shared Mouser basket and the modules separately, print the drive box, and check the board before first power."
---

# Build & order

This page is the shopping and ordering list for a RoofRoof controller built on the **carrier board v2.0**: a
100 x 90 mm, 2-layer board that a [Waveshare ESP32-S3-ETH](https://www.waveshare.com/esp32-s3-eth.htm) plugs into.
Every part is through-hole and hand-soldered except one, the WS2812B status LED, which is a surface-mount part on
large hand-solder pads.
The board carries the 12 V input protection (PTC fuse, TVS, reverse-polarity MOSFET), a 5 V switching regulator,
a 5 V buffer for the IBT-2's control lines with pull-downs that hold the motor off from power-up, and the
conditioning for the Hall sensor, the 12 V supply sense, the current sense and the park switches, on JST-XH and
pluggable-terminal connectors.

!!! warning "The ESP32-S3-ETH has its own firmware build"
    The ESP32-S3-ETH runs its own build (`esp32s3eth`, layout `s3e16`), not the classic ESP32's image
    ([Flashing](../getting-started/flashing.md#esp32-s3-eth-on-the-carrier-v20)). Its pins are the preset
    **ESP32-S3-ETH + carrier v2** ([Wiring](wiring.md#esp32-s3-eth-roofroof-carrier-v20)). Check the board on the bench
    ([Commissioning](commissioning.md#the-esp32-s3-eth-on-the-carrier-v20)) before you wire it to a roof.

    There is no RoofRoof release yet (no GitHub release or tag exists), for any board: firmware is built from
    source as [BUILD.md](https://github.com/DeanJ87/RoofRoof/blob/main/BUILD.md) describes.

!!! note "The other hardware pages"
    [Wiring](wiring.md#esp32-s3-eth-roofroof-carrier-v20) has the v2.0 board's pins and
    [Commissioning](commissioning.md#the-esp32-s3-eth-on-the-carrier-v20) its bench checks. The
    [quick bench test](quick-bench-test.md) and [calibration](calibration.md) give readings for the ESP32 DevKit
    and the WT32-ETH01 carrier v1. For the v2.0 board use the [connector table](#v20-connectors) and the
    [v2.0 measurements](#check-the-board-before-first-power) on this page; the general rules on those pages (the EN
    pull-down, the star ground, the Hall noise rules) still apply.

!!! info "Links on this page"
    The shop links on this page are plain links: none of them is an affiliate link, and nobody is paid when you use
    them. If that ever changes, this note will say so.

## Downloads

| File | What it is |
|---|---|
| [RoofRoof-Carrier-S3ETH-v2.0-gerbers.zip](files/RoofRoof-Carrier-S3ETH-v2.0-gerbers.zip) | Gerbers and drill files. This zip is what you upload to the board maker |
| [RoofRoof-Carrier-S3ETH-v2.0-hand-bom.csv](files/RoofRoof-Carrier-S3ETH-v2.0-hand-bom.csv) | The hand-assembly bill of materials: every part with its references, value, a manufacturer part number, quantity on the board, a quantity to buy (with spares) and whether it is in the Mouser basket, plus the off-board parts, the drive-box hardware and the tools |
| [RoofRoof-Carrier-S3ETH-v2.0-schematic.pdf](files/RoofRoof-Carrier-S3ETH-v2.0-schematic.pdf) | The schematic |
| [Interactive BOM / placement guide (open while soldering)](files/RoofRoof-Carrier-S3ETH-v2.0-ibom.html) | The board's parts grouped by value, with each part's place on the top and bottom of the board: click a line to light up its pads, and tick off each part as you fit it (the ticks stay in your browser). One HTML file that works offline too: save it and open it from your disk |

## The board

3D renders of the carrier v2.0 from the KiCad design, without the module plugged in. Click a picture for the full
size. The three PTC fuses (F1-F3) have no 3D model, so they show as outlines only.

<div class="rr-gallery" markdown>
<figure markdown="span">
  [![3D render of the top of the carrier v2.0. Along the top edge, the two 1x20 sockets for the Waveshare ESP32-S3-ETH with the UART header below them; in the middle, the DIP-14 socket for U2 (74HCT125); on the right edge, the 8-pin IBT-2 and 3-pin Hall JST-XH headers; bottom left, the green 12 V terminal, Q1 and the input diodes; along the bottom edge, the PARK A, PARK B and AUX headers.](images/carrier-v2.0-top.webp){ loading=lazy }](images/carrier-v2.0-top.webp)
  <figcaption>Top: every part goes on this side</figcaption>
</figure>
<figure markdown="span">
  [![Angled 3D render of the carrier v2.0 with its parts fitted: the module sockets and the UART pins at the back, the IBT-2 and Hall headers on the right, the 12 V terminal, Q1 and the electrolytic capacitors at the front left, and the three 2-pin contact-input headers at the front right.](images/carrier-v2.0-angle.webp){ loading=lazy }](images/carrier-v2.0-angle.webp)
  <figcaption>The fitted board from the front</figcaption>
</figure>
<figure markdown="span">
  [![3D render of the underside of the carrier v2.0: the solder side, with no parts, only pads, tracks and the silkscreen text "github.com/DeanJ87/RoofRoof, RoofRoof carrier v2.0 S3-ETH 2026-12".](images/carrier-v2.0-bottom.webp){ loading=lazy }](images/carrier-v2.0-bottom.webp)
  <figcaption>Bottom: the solder side</figcaption>
</figure>
</div>

**[Interactive BOM / placement guide (open while soldering)](files/RoofRoof-Carrier-S3ETH-v2.0-ibom.html)**: the
parts list next to a drawing of the board. Click a line to see where its parts go, or click a part on the board to
find its line.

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

### The Mouser basket

**[Open the shared RoofRoof basket on Mouser](https://www.mouser.co.uk/en/Tools/SavedCart/Share?AccessID=ad77e92717)**
(42 lines, about £60 before VAT in December 2026; prices and stock change).

It holds **every board part except the WS2812B-B/W status LED**, in the "qty to buy" quantities of the
[hand BOM](files/RoofRoof-Carrier-S3ETH-v2.0-hand-bom.csv) with a few spares, and the small parts that go with
them:

- all the resistors (R27/R28 included), the 100 nF, 1 µF and 10 µF ceramics and the electrolytics;
- the diodes (1N4744A included), the TVS, the PTC fuses, Q1 (IPP029N06N), the regulator and U2 (74HCT125);
- the JST-XH headers (B2B, B3B, B8B), their XHP-2/3/8 housings and 25 SXH crimp contacts;
- three 1x20 female sockets (Samtec SSW-120-01-T-S) for the module, a 1x40 male header strip, the DIP-14 socket
  for U2, the J1 plug, the BOOT/RESET switches, the test loops;
- the off-board 1000 µF 25 V capacitor for the IBT-2.

Two lines are substitutions for the BOM's part number, equivalent or better:

| Ref | BOM part | In the basket |
|---|---|---|
| C5 | 22 µF 16 V, Panasonic EEU-FR1C220 | Rubycon 50YXS22MEFC5X11 (22 µF 50 V, 5 x 11 mm, 2 mm pitch) |
| C12 | 10 µF 16 V, Panasonic EEU-FC1C100 | Panasonic EEU-FR1H100 (10 µF 50 V) |

**Not in the basket:**

- the **WS2812B-B/W** status LED (D15): order it from LCSC, part **C114586**;
- the modules: the **Waveshare ESP32-S3-ETH** and the **IBT-2**;
- the screws, standoffs and the drive box's hardware ([below](#3-print-the-drive-box));
- wire, heat-shrink and cable ties;
- the SS49E Hall sensor and magnets, the park switches, the motor and the 12 V supply.

The hand BOM's last column says which line is in the basket. The generic parts don't have to come from Mouser:
**resistors** (1/4 W, 1 % metal film), **ceramic capacitors** (X7R, 5.08 mm leads), **JST-XH headers, housings and
crimps**, and **2.54 mm headers and sockets** are the same from any supplier. Match the value, rating and lead pitch
in the BOM. The parts worth buying exactly as listed are the regulator (RECOM R-78E5.0-1.0), the buffer (74HCT125, an
**HCT** part), the reverse-polarity MOSFET (Q1, or a drop-in that meets the limits in its BOM line), the PTC fuses,
the TVS diode and the WS2812B-B/W LED.

**R27 and R28 (1 kΩ, not fitted by default)** set the current-sense range. A stock IBT-2 has 10 kΩ IS resistors:
with them the current reads about **1.13 A per volt** and **saturates at about 5 A**, so a `roof.maxCurrentAmps`
above about 4.5 A can never trip. Fit R27 and R28 for a higher range (about 9.6 A/V, full scale about 40 A), then
[calibrate](calibration.md#current-sense) either way. Current sense is optional and off by default.

### Modules and parts bought separately

| Part | Notes |
|---|---|
| **Waveshare ESP32-S3-ETH** (SKU 28972) | The controller module: ESP32-S3 with 8 MB PSRAM, 16 MB flash and W5500 Ethernet. It plugs into the board's two 1x20 sockets (two 1x20 male headers usually come with it). No PoE module needed |
| **IBT-2 (BTS7960) motor driver** | The H-bridge for the motor. Its 2x4 control header is desoldered and an 8-wire cable soldered in (see [Assembly notes](#assembly-notes)) |
| **12 V supply** | **12 V nominal**, for example a Mean Well LRS-150-12 (adjustable 10.2-13.8 V). **Never above about 15 V, and never 24 V**: the TVS diode (P6KE18CA, 15.3 V standoff) starts conducting above that, and the supply sense reads up to about 16 V. The motor sets the current you need |
| **WS2812B-B/W** status LED | LCSC C114586 (not on Mouser) |
| **SS49E linear Hall sensor** and magnets | Roof position. On v2.0 the divider is on the board: the sensor wires straight to J5 |
| **5840-31ZY 12 V worm-gear motor** | The roof drive (pick the gear ratio for your roof) |
| Park switches (optional) | None, one or two (A and B). The standard is a **magnetic reed switch** (normally open) plus a magnet per axis, mounted on the mount so the switch closes only at park. Reed switches are dry contacts and need no power. N.I.N.A. alone can confirm the park, so switches are an extra, not a requirement ([park switches](wiring.md#which-way-round-the-switches-read)) |
| Cable and wire | 26 AWG stranded hook-up wire, 18 AWG for 12 V and the IBT-2 star return. A 3-core shielded cable only if the Hall sensor sits away from the board (in the drive box it doesn't) |

## v2.0 connectors

| Connector | Silkscreen | Pins |
|---|---|---|
| J1 (5.08 mm pluggable terminal) | 12V IN | **1 = +12 V, 2 = GND**. 12 V nominal; never above about 15 V |
| J3 (JST-XH 2) | PARK A | 1 = park A contact, 2 = GND |
| J6 (JST-XH 2) | PARK B | 1 = park B contact, 2 = GND |
| J7 (JST-XH 2) | AUX | 1 = spare contact input, 2 = GND (not used by the current firmware) |
| J4 (JST-XH 8) | IBT-2 | 1 RPWM, 2 LPWM, 3 R_EN, 4 L_EN, 5 R_IS, 6 L_IS, 7 VCC (5 V), 8 GND |
| J5 (JST-XH 3) | HALL | 1 = 5 V, 2 = GND, 3 = OUT (SS49E) |
| J8 (1x5 male, 2.54 mm) | UART | 1 U0TX, 2 U0RX, 3 ESP_EN, 4 IO0, 5 GND, at 3.3 V |
| SW1 / SW2 | BOOT / RESET | BOOT pulls IO0 to GND, RESET pulls EN to GND. Bootloader: hold BOOT, tap RESET, release BOOT |

**The park and AUX inputs are contact inputs, with no supply on the connector.** Each has a 1.5 kΩ pull-up to
3.3 V on the board and reads a closed contact to GND as low. The park sensors are **magnetic reed switches**,
normally open and closed when the magnet is at park: dry contacts that need no power, wired IN to GND. A powered
Hall-effect park sensor is **not supported** on v2.0.

## 3. Print the drive box

The 3D-printed drive box is on Printables:
[RoofRoof roll-off observatory roof drive box](https://www.printables.com/model/1964158-roofroof-roll-off-observatory-roof-drive-box-motor).
It holds the 5840-31ZY motor, the IBT-2 and the carrier board: a body, lid, hood, a lid gasket and a tray. For the
v2.0 board print the **carrier tray** (`tray_carrier.stl`), which takes the carrier and the IBT-2 on M3 heat-set
inserts. Print it all in PETG or ASA, not PLA.

<div class="rr-gallery rr-gallery--light" markdown>
<figure markdown="span">
  [![Render of the drive box assembled on its OSB carrier, with the roof batten behind it and the hood across its top. The lid is drawn see-through, so the gasket in its groove and the inside of the empty box show.](images/drive-box-assembly.webp){ loading=lazy }](images/drive-box-assembly.webp)
  <figcaption>Assembled, with the hood on top</figcaption>
</figure>
<figure markdown="span">
  [![Render of the drive box with the lid off: the carrier board and the IBT-2 (red) stand on the tray inside, and the gasket (orange) runs round the opening.](images/drive-box-open.webp){ loading=lazy }](images/drive-box-open.webp)
  <figcaption>Lid off: the carrier and the IBT-2 on the tray</figcaption>
</figure>
<figure markdown="span">
  [![View straight into the drive box with the lid off: the carrier board fills the right of the tray, the IBT-2 sits bottom left, and the panel connectors and cable gland pass through the left wall.](images/drive-box-tray-layout.webp){ loading=lazy }](images/drive-box-tray-layout.webp)
  <figcaption>The tray layout, looking into the box</figcaption>
</figure>
<figure markdown="span">
  [![Labelled section through the drive box and the roof drive: the roof batten with a magnet set into it and the 06B chain underneath; the 12T sprocket and its hub on the gearbox shaft; the 8 x 16 x 5 mm lip seal in the shaft bore; the Hall sensor behind a 1.2 mm skin in the wall; the hood over the top; the lid, screwed to the ears, with a 3 mm cord in a 2.4 mm groove; the tray on four posts with the IBT-2; the flat floor bolted through to the OSB carrier; and the shaft centre 96.6 mm above the carrier.](images/drive-box-section.webp){ loading=lazy }](images/drive-box-section.webp)
  <figcaption>Section through the box and the roof drive</figcaption>
</figure>
</div>

### The parts in 3D

Drag to turn a part, scroll or pinch to zoom. The parts are shown one at a time, as they are printed; the STL files
to print are on [Printables](https://www.printables.com/model/1964158-roofroof-roll-off-observatory-roof-drive-box-motor).

<div class="rr-model">
  <model-viewer src="../models/drive-box-body.glb" alt="3D model of the drive box body: an open-sided box with four ears for the lid screws, the holes for the gearbox shaft and the panel connectors, and the posts for the tray." camera-controls auto-rotate rotation-per-second="18deg" interaction-prompt="none" camera-orbit="-35deg 65deg auto" shadow-intensity="0.8" exposure="0.9" tone-mapping="neutral" loading="lazy" reveal="auto"></model-viewer>
  <div class="rr-model-parts" role="group" aria-label="Part to show">
    <button type="button" aria-pressed="true" data-src="../models/drive-box-body.glb" data-alt="3D model of the drive box body: an open-sided box with four ears for the lid screws, the holes for the gearbox shaft and the panel connectors, and the posts for the tray.">Body</button>
    <button type="button" aria-pressed="false" data-src="../models/drive-box-lid.glb" data-alt="3D model of the drive box lid: a flat plate with a groove for the 3 mm gasket cord and four screw holes for the body's ears.">Lid</button>
    <button type="button" aria-pressed="false" data-src="../models/drive-box-tray-carrier.glb" data-alt="3D model of the carrier tray: a plate with four bosses for the carrier board and four standoffs for the IBT-2, all for M3 heat-set inserts.">Carrier tray</button>
    <button type="button" aria-pressed="false" data-src="../models/drive-box-hood.glb" data-alt="3D model of the hood: a flat plate with two screw bosses, fitted at a slope over the top of the box to shed rain.">Hood</button>
    <button type="button" aria-pressed="true" data-action="rotate">Turn slowly</button>
  </div>
  <p class="rr-model-status" role="status">Showing: Body.</p>
</div>

**In the drive box the carrier screws straight onto the tray**: four **M3 x 6** screws into the M3 inserts in the
tray's 8 mm bosses, no standoffs. Don't use longer screws: the insert holes are 6 mm deep, and an M3 x 6 through the
1.6 mm board leaves about 4.4 mm in the insert. Standoffs (M3 x 10 female-female, **brass or another metal, never
nylon**, with two M3 x 6 screws each) are only for a bench setup or another enclosure.

The box's hardware (none of it in the basket):

| Qty | Part | Where |
|---|---|---|
| 18 | M3 heat-set inserts, for a 4.0 mm hole, up to 6 mm long | 4 lid ears, 4 tray posts, 2 hood, 4 carrier bosses, 4 IBT-2 standoffs |
| 4 | M3 x 10 screws | lid to the ears |
| 4 | M3 x 8 screws | tray to the body's posts |
| 2 | M3 x 16 screws | hood |
| 4 + 4 | M3 x 6 screws | carrier and IBT-2 to the tray |
| 4 | M4 button-head screws, length to suit your gearbox | gearbox to the shaft face, heads in the counterbores |
| 1 | Lip seal 8 x 16 x 5 mm | shaft bore |
| 1 | 3 mm silicone cord (cut and joined), or the printed TPU gasket | lid seal, in the lid's groove |
| 1 | M20 cable gland | network cable |
| 1 | GX12 2-pin, male panel connector and female cable plug | 12 V in (check its current rating against your motor) |
| 1 | GX12 4-pin, female panel connector and male cable plug | park reed switches |
| 1 | M12 breather vent | stops the box pumping in damp air |

### Drive-box field connectors

Rules: every connector differs in size or pin count, so nothing can be plugged into the wrong one; the side that
supplies power carries the **female** half; the pin order follows the board header.

| Connector | Pins | Gender | To the carrier |
|---|---|---|---|
| 12 V in, GX12 2-pin | 1 = +12 V, 2 = GND | supply cable end female, box panel male | J1 (1 = +12 V, 2 = GND) |
| PARK, GX12 4-pin | 1 = park A, 2 = park B, 3 = GND, 4 = not connected | unpowered, so either works; panel female to match | pin 1 to J3 pin 1, pin 2 to J6 pin 1, pin 3 to J3/J6 pin 2 (GND) |
| LAN, Cat5e/6 through the M20 gland | T568B | crimped inside the box | the ESP32-S3-ETH's RJ45 |

!!! warning "Power off"
    Plug and unplug the GX12 connectors only with the 12 V off. They are not made to be mated live.

The SS49E sits in a pocket in the box's shaft face, a short lead from J5, so the Hall run needs no shielded cable.

## 4. Tools

- Soldering iron with a chisel tip (the TO-220 and DO-201 leads need heat), solder, flux.
- A **heat-set insert tip** for M3 on the iron, for the drive box's inserts.
- Desoldering pump or wick, to take the IBT-2's 2x4 header off.
- A **JST-XH crimper** for 2.5 mm pitch, 26-22 AWG contacts, for example an **IWISS SN-01BM** or Engineer PA-09.
  Or skip crimping: buy **pre-crimped JST-XH leads** (wires with the contacts already on) and push them into the
  housings.
- Heat gun for heat-shrink, flush cutters, wire strippers.
- A multimeter (the checks below use one).
- Optional: acrylic conformal coating (for example MG Chemicals 419D) and masking tape, for a board that lives in a
  damp roof box.

## Assembly notes

- **Keep the [interactive BOM](files/RoofRoof-Carrier-S3ETH-v2.0-ibom.html) open while you solder**: it shows
  where each part goes and lets you tick parts off as you fit them.
- **The status LED first.** Solder D15, the surface-mount WS2812B, before anything else, while the board still lies
  flat. Its **cut corner is pin 3 (VSS)**; match it to the silkscreen. It is moisture-sensitive (MSL 5a): solder it
  within 24 hours of opening its bag, or bake it at 70-75 °C for at least 12 hours first.
- **Then lowest parts first:** resistors and diodes, then the ceramic capacitors, the DIP-14 socket for U2, the
  connectors, switches and sockets, the electrolytics, the regulator, and Q1 last. Leave R27 and R28 empty unless you
  want the higher current-sense range. Mind the polarity of the diodes, the electrolytics and the TO-220 (the
  silkscreen shows Q1's G-D-S and the regulator's IN-GND-OUT).
- **The module's headers.** If the ESP32-S3-ETH came without headers, solder two 1x20 male headers to its underside
  (the side away from the RJ45, long pins pointing down). Plug the headers into the board's sockets first and sit the
  module on them while you solder, so they come out straight. The module plugs in **RJ45 up**; a cable tie through
  the two slots over the RJ45 end stops an Ethernet plug from rocking it.
- **U2 goes in a socket** and is plugged in after soldering, pin 1 notch to the left.
- **The IBT-2 cable** is 8 separate 26 AWG wires: a JST XHP-8 housing at the board end (pins 1-8 = RPWM, LPWM, R_EN,
  L_EN, R_IS, L_IS, VCC, GND, straight through), **soldered** into the IBT-2's control holes at the other end after
  its 2x4 header is desoldered, each joint heat-shrunk and the bundle cable-tied to the IBT-2 for strain relief. A
  single-row XH housing can't sit on the IBT-2's 2x4 grid and Dupont plugs don't latch. Check your IBT-2's own pin
  labels (batches differ) and ring out all 8 wires before first power.
- **Ground as a star:** the IBT-2's B- and the board's 12 V GND each go on their own wire to the supply's negative
  terminal. Never return motor current through the IBT-2 cable. Fit the 1000 µF capacitor across the IBT-2's B+/B-
  screws, with short, twisted leads.
- **Mounting:** in the drive box, M3 x 6 screws straight into the tray's inserts; on the bench, M3 x 10 brass
  standoffs (never nylon).
- **Conformal coating** (optional): coat both sides except the connectors (J1, J3-J8), the BOOT and RESET switches
  (SW1, SW2), the module and U2 sockets, the test loops and pads, and the cable-tie slots; mask those first and let
  it cure before plugging the module and U2 in.

## Check the board before first power

With the module and U2 out, the IBT-2 cable unplugged and no power:

| Between | Expected | What it proves |
|---|---|---|
| TP EN5 and GND | 15 kΩ (about 10 kΩ with the IBT-2 cable plugged in) | R21, the IBT-2-side EN pull-down |
| U2 socket pin 9 and GND | 10 kΩ | R9, the buffer-input EN pull-down |
| TP M_EN and GND | 11 kΩ (1k + 10k) | R26 + R9 |
| TP RPWM and GND, TP LPWM and GND | 11 kΩ each | R24 + R10, R25 + R11 |
| TP PARK_A, PARK_B and RAIN, each to TP 3V3 | 3.7 kΩ (2.2k + 1.5k) | each contact input's series resistor and pull-up |
| TP5 GND and J4 pin 8 | 0.5-0.8 Ω (up to 1.2 Ω just after a trip) | F3, the PTC in the IBT-2 cable's GND |
| J1 pin 2 and TP5 GND, meter on diode test, red on TP5 | about 0.4-0.6 V one way, open (OL) the other. If it reads near 0 V both ways, the gate is still charged: short TP5 to Q1's gate (the R30 end) and measure again | Q1's body diode, and Q1 not shorted |

Then fit U2, plug the module in and hold **RESET**, and switch 12 V on: TP RPWM5, LPWM5 and EN5 read 0 V, and J1
pin 2 to TP5 GND reads under 20 mV (Q1 on).

## Then

Wire it up and bring it into service with the existing guides, keeping in mind that their pin numbers and
readings are for v1 and the DevKit (see the note at the top):

1. [Wiring](wiring.md): the EN pull-down, the voltage dividers and the Hall sensor.
2. [Quick bench test](quick-bench-test.md): the board, the IBT-2 and the motor on the bench before the Hall exists.
3. [Commissioning guide](commissioning.md) and its [printable checklist](commissioning-checklist.md).
4. [Calibration](calibration.md).
