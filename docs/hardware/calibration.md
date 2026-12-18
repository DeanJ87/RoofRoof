---
description: "Calibrating the roof controller: the Hall sensor thresholds and polarity from the live reading, the 12 V supply reading, and the current-sense scale."
---

# Calibration

!!! note "Pins and readings for v1 and the DevKit"
    The pin numbers and commissioning readings on this page are for the ESP32 DevKit and the WT32-ETH01 carrier v1. For the carrier v2.0, use the connector table and the v2.0 measurements on [Build & order](build-and-order.md#v20-connectors); its firmware isn't released yet. The general rules here still apply.

The roof's real numbers are settings, measured once the roof is built: the Hall thresholds and which end reads high, the travel and speed, and (if fitted) the current-sense scale. This page covers the readings the controller takes from the board. The live values are in the `roof` section of [`GET /api/status`](../api/rest.md#get-apistatus); settings are changed on the **Roof** tab of **Settings** ([Configuration](../user-guide/configuration.md)) or with [`POST /api/config`](../api/rest.md#post-apiconfig). The dashboard's [Roof card](../user-guide/dashboard.md#roof) shows the live readings.

!!! danger "Motor disconnected"
    Calibrate with the motor's leads disconnected from the IBT-2 (or the motor supply off), until the Hall thresholds are set and checked. A wrong threshold can make the controller see a magnet that isn't there.

Read the roof section with:

```bash
curl -s http://roofroof.local/api/status | python3 -c 'import json,sys; print(json.dumps(json.load(sys.stdin)["roof"], indent=2))'
```

---

## Hall sensor

The controller reads the SS49E on GPIO39 (on both presets) as raw 12-bit counts (0-4095), the median of nine readings every 20 ms: `roof.hall.counts`. `roof.hall.level` is how it classifies that reading against the thresholds: `low`, `between`, `high`, `rail` (a disconnected or shorted sensor) or `unsettled` (not settled yet). The level is classified from the median of the last five readings, and a change counts only once it has held for 200 ms, so a burst of motor noise can't read as a magnet.

In the web UI, the **Hall reading** on the dashboard's Roof card and in **Settings → Roof → Hall sensor** is drawn on its 0-4095 scale with the two thresholds marked; in Settings the marks follow the thresholds as you type them, before you save, so you can see each end's reading fall past its mark.

With the motor connected and the roof built, [Teach the ends](../user-guide/calibration-run.md#teach-the-ends) does this for you: you jog the roof to each end and part-way, and it proposes the high end and both thresholds by the rule below. The steps here are for a roof without its motor yet.

The worm gear holds the roof wherever it stops, so with the motor disconnected the roof doesn't move by hand. Take the end readings by bringing the sensor to each magnet instead: on a sensor that isn't fixed yet, hold it where it will sit at each end; on a fixed sensor, unbolt each magnet in turn and hold it at its stopping position in front of the sensor.

1. **Between the magnets.** With no magnet near the sensor, note `roof.hall.counts`: the resting value, typically about 2000 with a 10k/20k divider.
2. **At each end.** Hold the closed end's magnet where it sits when the roof is closed, and note the counts; then the open end's. One reads well above the resting value and the other well below (the magnets have opposite poles). Repeat a few millimetres short of the stopping position: the roof must still read past the threshold there.
3. **Which end is high.** Set `roof.hallHighEnd` to the end that read high (`open` or `closed`).
4. **Thresholds.** Set `roof.hallHighCounts` about halfway between the resting value and the high end's reading, and `roof.hallLowCounts` about halfway between the resting value and the low end's reading. They must be at least 80 counts apart and inside 500-3995. Leave a margin: leaving a magnet needs the reading 40 counts back past its threshold. Never put a threshold just past a magnet's reading (for example 1400 for a magnet that reads 1370): motor noise carries the reading back across it as the roof leaves, and the controller sees the magnet again. The [calibration run](../user-guide/calibration-run.md) and the teach propose the halfway points.
5. **Check.** At each end `roof.state` is that end's (`closed` or `open`), and between them `unknown` (or `stopped` after a stopped move).

```bash
curl -X POST http://roofroof.local/api/config -H "Content-Type: application/json" \
  -d '{"roof": {"hallHighEnd": "open", "hallHighCounts": 2900, "hallLowCounts": 1150}}'
```

A reading at 400 counts or below, or 4065 or above, is a rail: three of them among the last eight latch a `hallRail` fault. Through its 10k/20k divider the SS49E's lowest output reads about 650 counts, so a reading under 400 is never a magnet: it is a lost 5 V or ground at the sensor (the divider pulls the pin towards 0). With the divider fitted, a disconnected sensor output reads 0.

## Supply

`roof.supplyVolts` is the 12 V supply measured on GPIO36 through the 100k/22k divider, with the ESP32's factory ADC calibration. Measure the supply at the IBT-2's input with a meter and compare: within about 0.2 V is normal. `roof.supplyLow` is true when the supply is unreadable or below `roof.minSupplyVolts` (open and close are refused; during a move it is a fault). A reading of 0 V usually means the divider isn't connected.

## Current sense

Optional, and off by default (`roof.currentSenseEnabled`). The IBT-2's R_IS and L_IS outputs go through 10k/20k dividers to their inputs (GPIO34 and GPIO35 on a DevKit, IO35 and IO32 on the WT32 carrier). The controller reads them only with current sense on, takes the larger of the two, undoes the divider (× 30 / 20) and multiplies by `roof.currentAmpsPerVolt`: the motor amps per volt at the IS output. The default, 8.5 A/V, is the BTS7960's typical sense ratio (about 8500) into a 1 kΩ sense resistor; boards and chips vary.

**A stock IBT-2 needs a different scale and has a lower range.** Most IBT-2 boards have 10 kΩ IS resistors, not 1 kΩ: with the divider in parallel that reads about **1.13 A/V**, and the reading **saturates at about 5 A**. So a `roof.maxCurrentAmps` above about 4.5 A never trips on a stock board. Either keep the limit below about 4.5 A, or fit 1 kΩ from R_IS and L_IS to GND (**R27 and R28** on the carrier v2.0, not fitted by default) for about 9.6 A/V and a range of about 40 A. Start from the matching scale, then calibrate below.

The firmware divides the reading by the PWM duty that was applied (the sense output only follows the motor while its side is on), so compare at full duty first.

**Broken-wire floor (optional).** `roof.minRunningAmps` (0 = off, the default) makes a running current below it, after a second of driving, a `currentUnreadable` fault. The ESP32's ADC reads nothing below roughly 0.1-0.15 V, about 1.5-2.5 A at the default scale, so measure before setting it: unplug one sense wire and note `roof.motorAmps` while the motor runs, then note the lowest steady running current at the slow duty. Set the floor between the two only if they are clearly apart; otherwise leave it at 0 and use the pull-up on the [wiring page](wiring.md#current-sense).

1. With current sense on and the motor disconnected, `roof.motorAmps` should read near 0.
2. Connect the motor with a clamp meter (or a meter in series) on one motor lead, open the roof under supervision, and compare `roof.motorAmps` with the meter during steady running.
3. Set `roof.currentAmpsPerVolt` to its current value × (meter amps ÷ `roof.motorAmps`).
4. Set `roof.maxCurrentAmps` above the steady running current and the start-up surge (which lasts well under the 250 ms the controller allows), and below the stall current. On a stock IBT-2 without the 1 kΩ resistors, keep it below about 4.5 A: the reading can't go higher than about 5 A.

### Without current sense

Current sense is not fitted on the first roof, and the firmware never needs it. A [blind close](../user-guide/roof-motion.md#blind-close) (the automatic close with a dead Hall sensor) then judges a stall from the 12 V supply instead: the supply sags about a volt while the motor runs and further when the chain stalls at the end, and `roof.blindSagVolts` (2.0 V by default) is the extra sag that stops it. Measure it as [commissioning stage 8](commissioning.md#stage-8-first-attended-moves-on-the-real-roof) describes. With current sense on, `roof.maxCurrentAmps` also stops a stalled blind close as `overCurrent`.

## Travel and speed

The [calibration run](../user-guide/calibration-run.md) measures them with the motor connected: it times a slow open and close (and optionally a pair at the top duty) and proposes the speed for the travel you measured, the timeout margin, which end reads high and thresholds clear of the in-between noise. By hand: measure the travel between the two magnets' trigger points and set `roof.travelMm`; time a full move at 100% duty and set `roof.speedMmPerSecond` (travel ÷ seconds). Leave `roof.slowSpeedMmPerSecond` at 0 (speed proportional to the duty) or time a full travel at the slow duty and set it to travel ÷ seconds, with `roof.slowSpeedDutyPercent` = `roof.slowDutyPercent`. The [Roof motion](../user-guide/roof-motion.md#settings) page explains how the timeouts and the slow-down come from them.
