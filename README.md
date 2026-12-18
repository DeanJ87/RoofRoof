# RoofRoof

ESP32 firmware for a roll-off observatory roof: an ASCOM Alpaca Dome for N.I.N.A. that closes
the roof when the weather turns unsafe, but only onto a parked mount.

Built on the SQMeter platform. The rules every change is checked against are in
[`.specify/memory/constitution.md`](.specify/memory/constitution.md).

**Status:** in development. The device serves its web UI, REST API, live status, MQTT with Home Assistant
discovery, the roof as an ASCOM Alpaca Dome and push alerts, and it holds the motor driver off from boot. The
roof opens and closes on a person's or an imaging app's command (and, when switched on, an MQTT or Home
Assistant command), within the safety rules, and closes by itself onto a parked mount when the weather turns
unsafe. Its state goes out over MQTT, with a Home Assistant roof cover.

## Documentation

The documentation is published at **<https://deanj87.github.io/RoofRoof/>**, with a [live demo](https://deanj87.github.io/RoofRoof/demo/) of the web UI that runs the firmware's own logic in your browser.

## Build your own

[Build & order](https://deanj87.github.io/RoofRoof/hardware/build-and-order/) ([source](docs/hardware/build-and-order.md)) has the carrier board's Gerbers, BOM and schematic, how to order the board from JLCPCB, the parts and modules to buy, the 3D-printed drive box and the tools. Then follow the [wiring](docs/hardware/wiring.md) and [commissioning](docs/hardware/commissioning.md) guides.

## Where to look

- [`docs/hardware/commissioning.md`](docs/hardware/commissioning.md): the ordered procedure for bringing up a new roof, with a [printable checklist](docs/hardware/commissioning-checklist.md)
- [`docs/hardware/wiring.md`](docs/hardware/wiring.md): the pin tables of the two boards (an ESP32 DevKit on WiFi, a WT32-ETH01 on wired Ethernet) and the required 10 kΩ pull-down on the motor driver's EN pin
- [`BUILD.md`](BUILD.md) and [`DEV_WORKFLOW.md`](DEV_WORKFLOW.md): build, flash and develop
- [`CONTRIBUTING.md`](CONTRIBUTING.md) and [`SECURITY.md`](SECURITY.md)
- [`docs/`](docs/index.md): the documentation sources. The **Docs & Demo** workflow builds the docs and the live demo on every pull request (as the `site` artifact) and publishes them on [GitHub Pages](https://deanj87.github.io/RoofRoof/) from `main`.
