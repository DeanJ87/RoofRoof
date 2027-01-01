---
description: "Fix common RoofRoof problems: WiFi, the web UI, IPv6, uploads, Alpaca clients, alerts, MQTT and the motor driver's idle state."
---

# Troubleshooting

---

## WiFi Won't Connect

1. Confirm the SSID is 2.4 GHz — ESP32 doesn't support 5 GHz
2. Check password (case-sensitive)
3. Move the device closer to the router for initial setup
4. If the **RoofRoof-Setup** hotspot never appears, wait 45 seconds after power-on with a saved network that can't be joined, or do a full erase and re-flash ([Resetting everything](#resetting-everything))

See [First Boot](../getting-started/first-setup.md).

---

## Link up but no address

The Ethernet cable has a link (the RJ45's lights are on, and the status shows `"link": true`) but the device never gets an address:

1. **Check the switch port isn't a tagged-only (trunk) port.** A port that carries only tagged VLAN traffic delivers frames the device can't use, so its DHCP request is never answered. Give the device an untagged (access) port on the network you want it on. On a managed switch or UniFi this is the port's profile or native VLAN.
2. Check that a DHCP server answers on that network: plug a laptop into the same port and cable.
3. On the ESP32-S3-ETH, the log says *"Link up, no address yet: N frames sent (F failed), R received; SPI errors E"* once a minute. Frames sent with none failed mean the device transmits. A low received count, or only tagged traffic, points at the switch port. SPI errors point at the module seated in its sockets.

---

## Web UI Not Loading

**`ERR_CONNECTION_REFUSED` or blank page:**

1. Verify the filesystem was flashed — upload the web UI file on **Updates**, or `pio run --target uploadfs`
2. Check serial logs for `LittleFS mount failed`
3. Re-upload the filesystem (a connection drop during the web UI write leaves it unavailable until a later upload succeeds; the REST API and update endpoints stay reachable)
4. If still broken, flash the release's USB package ([USB flash](../getting-started/usb-flash.md))

---

## Can't Reach the Device Over IPv6

- **System → WiFi** should list a `link-local` address; if it lists none, check **Settings → Network → IPv6** is on and restart the device.
- No `global`/`local` address means the router isn't announcing an IPv6 prefix - link-local still works on the local network (`http://[fe80::...%en0]/` - add your computer's interface after `%`).
- `403 IPv6 requests are only accepted from the local network`: you're coming from outside the device's own network prefix (another VLAN, a VPN, the internet). Use the IPv4 address, or a VPN that puts you on the same network ([IPv6](../user-guide/ipv6.md)).
- Lookups of `roofroof.local` slow or IPv4-only: check mDNS is on; with IPv6 on, the device answers AAAA as well as A.

---

## An Upload Fails

1. Ensure stable power — don't run on a weak USB charger during flash
2. Check WiFi signal strength (RSSI better than -75 dBm)
3. Verify the `.bin` file is the right one: `roofroof-l2-firmware-*` for **Firmware**, `roofroof-l2-littlefs-*` for **Web UI**. The device refuses files for another product or layout and says why ("Not RoofRoof firmware.", "Wrong partition layout").
4. Don't navigate away from the update page during upload

If a new firmware doesn't finish starting (WiFi and the web server up), the device falls back to the previous app slot on its next boot. If it still doesn't respond, reflash via USB ([USB flash](../getting-started/usb-flash.md) - settings are kept).

"Could not activate partition" after an upload usually means the transfer was corrupted on a weak link - upload again. See [Updates](../user-guide/ota.md).

---

## N.I.N.A. Can't See the Device

1. **Settings → Network → ASCOM Alpaca** must be on, and the device restarted since.
2. Discovery is a UDP broadcast, which doesn't cross subnets or VLANs. If N.I.N.A.'s PC is on another network, add the device manually: its IP, port `80`.
3. The server lists one device, the roof's Dome (`curl http://<device-ip>/management/v1/configureddevices`). An empty list means Alpaca is off.
4. N.I.N.A. connects but Open or Close shows an error: the message says why (weather not safe, daylight, mount not parked, position unknown, a fault) - see [When a command is refused](../user-guide/alpaca.md#when-a-command-is-refused).

See [ASCOM Alpaca](../user-guide/alpaca.md).

---

## A Connection Is Refused Under Heavy Use

The network stack holds at most **16 TCP connections** at once on the classic ESP32, and **32** on the ESP32-S3-ETH, including ones that have just closed (they linger for a short while). `connections.tcpLimit` in `/api/status` gives the board's number.

What uses connections:

- live updates in open browser tabs: at most 3 per endpoint on the classic ESP32, 8 on the ESP32-S3-ETH (`connections.liveUpdates.limitPerEndpoint`), however many tabs are open
- MQTT: 1
- an imaging app: 1-2 per request burst (each Alpaca request is a short connection)
- internet alerts: 1 while sending

`/api/status` → `connections` shows who holds what: `liveUpdates` counts the clients, and `refused` and `stalledClosed` count live-update clients closed since the restart (refused because the board's limit of pages already had live updates, or closed because they stopped reading). `heap8Bit` gives the heap ordinary allocations use (`free`, `largest` block, `minFree` since the restart); `freeHeap` and `maxAllocHeap` also count about 59 KB of IRAM that they never use, so read `heap8Bit.largest` when judging fragmentation. `heap8Bit.reserveSpent` counts the times the device gave up its 2 KB emergency reserve so an allocation could succeed instead of restarting (spec 038); while it is spent, pages and non-essential reads get "busy" until the device takes the reserve back. `heap8Bit.largestLow15m` and `largestLow60m` give the lowest largest block over the last 15 and 60 minutes: a value that keeps falling over a session while `free` stays put is fragmentation (spec 045). `GET /api/diag/heap` shows where the heap went (regions, block sizes, the largest blocks, every task's stack, the free blocks with what sits between them, and the last hour minute by minute). After a network outage the device reconnects in steps so they don't all need memory at once (spec 048): the weather and park polls straight away; for the first 30 s at most 3 clients' connections at once (4 until a minute has passed), others answered `503` "busy" with `Retry-After: 2` to try again; MQTT 10 s after the network is back, its Home Assistant discovery one entity every 200 ms (nothing again when the broker kept it); alerts that waited for the network from 15 s, one every 5 s. `GET /api/diag/heap` lists each return with the heap's lowest point in the minute after it. A page that is refused says "Too many pages" with the board's limit and tries again every minute; close a tab you don't need.

`tools/soak/connection_soak.py --host <device-ip>` reproduces the worst case against a device and reports every request that failed.

---

## An Alert Didn't Arrive

Open the alerts bell. It lists the recent alerts with each channel's result. Common reasons for no alert:

- Alerts are paused (the bell in the header is crossed out) or **Send alerts** is off
- The event's level is **Off**
- The cooldown held it back; it's sent when the cooldown ends if things haven't changed back
- The channel failed - the bell's list shows each channel's result, e.g. Pushover "user identifier is not a valid user" means the user key (not the app token) is wrong
- The roof's critical alerts (**Mount didn't park**, **Roof didn't close**) ignore the pause, the send mode and **Send alerts**, but still need a channel switched on: with none set up the serial log is the only report. Press **Test** on the roof's rows to prove the channel ([Alerts](../user-guide/alerts.md#the-roof))
- "Roof open in daylight" and "Daylight check not working" need the daylight mode to be on, and the check to be able to run ([Daylight check not working](#daylight-check-not-working)) ([Alerts](../user-guide/alerts.md))

---

## Daylight Check Not Working

The alert **Daylight check not working** (or the Roof card's Daylight line saying **Location not set** or **Clock not set**) means the [daylight failsafe](../user-guide/close-on-unsafe.md#daylight-failsafe) can't tell day from night, so it does nothing: no daylight alert, no close and no refusal. It is sent once the check has been unable to run for 10 minutes, and only while the mode is **Alert** or **Alert and close**.

- **Location not set**: enter the latitude and longitude in **Settings → Roof → Daylight** and save. Latitude is north positive, longitude east positive.
- **Clock not set**: the device sets its clock by NTP. Check **Settings → Time** and that the device can reach an NTP server.
- If you don't want the check, set the mode to **Off**.

---

## Open Refused: Daylight

An Open from the web UI, N.I.N.A. or MQTT is refused with **Daylight: Sun 3.2° ≥ 0.0°**. The daylight failsafe is on **Alert and close** and the sun is at or above the threshold, so the roof is kept closed. There is no override for one open.

- To open the roof in daylight (solar imaging, or a test), set **Settings → Roof → Daylight** to **Alert** or **Off**.
- If the sun is not really up, check the latitude and longitude (east positive; a wrong sign puts the sun on the other side of the earth), the time zone and the **Sun altitude** threshold. The roof card's Daylight line shows the altitude the device works out.
- When the weather is also unsafe, the weather reason is the one shown.

---

## MQTT Not Publishing

1. Check `mqtt.enabled` is `true` in config
2. Ping the broker from another device to confirm it's reachable
3. Verify broker address and port
4. Check username/password if your broker requires auth
5. Watch broker logs: `mosquitto_sub -h broker -t "#" -v`

The topics the device publishes are listed in [MQTT](../user-guide/mqtt.md).

---

## The Motor Driver Moves Briefly at Power-On

Until the firmware starts, the ESP32's motor pins (EN, RPWM and LPWM) float, and a floating enable pin can switch the IBT-2 on. Fit the 10 kΩ pull-down from the enable pin to GND ([Wiring](../hardware/wiring.md#the-en-pull-down)), and confirm it with the [wiring check](../user-guide/pins.md#the-wiring-check). The firmware drives all three pins low as soon as `setup()` has read the saved settings (which hold the pins), roughly 300 ms after reset; with no board chosen or an invalid pin set it never drives them.

---

## Commissioning

Symptoms met while following the [commissioning guide](../hardware/commissioning.md). The roof's status (`roof.state`, `roof.fault`, `roof.hall`) is in [`GET /api/status`](../api/rest.md#get-apistatus); a latched fault stays until a person clears it.

| Symptom | Likely cause and what to do |
|---|---|
| The roof moves the wrong way, or `didNotLeave` after the first open | The motor turns the other way: stop it, set `roof.openDirection` to the other value, clear the fault ([Roof motion](../user-guide/roof-motion.md#timeouts-and-faults)) |
| `timeout` before the roof reaches the end | The speed setting is too high or the margin too small: re-measure the speed at 100% ([Calibration](../hardware/calibration.md#travel-and-speed)), or raise `roof.timeoutMarginSeconds`. A move from an unknown position (at the slow duty) that times out needs the measured slow speed, `roof.slowSpeedMmPerSecond`, from a [calibration run](../user-guide/calibration-run.md) |
| `wrongMagnet` | The other end's magnet was read: the Hall polarity is the wrong way round (`roof.hallHighEnd`) or the thresholds are too close to the resting value ([Calibration](../hardware/calibration.md#hall-sensor)) |
| `hallRail`, or `hall.counts` of 0 or 4095 | The Hall sensor is disconnected, shorted or its divider is missing; check the 5 V supply and that the output goes through the divider ([Wiring](../hardware/wiring.md#hall-sensor-ss49e)). Meanwhile a person at the roof can still nudge it from the Calibrate page ([Nudging without the Hall sensor](../user-guide/roof-motion.md#nudging-without-the-hall-sensor)) |
| `endTooEarly`, or the roof reported open (or closed) part-way | The end's level was read where the roof can't be: a stray field, a shifted magnet, or a threshold taught too close to the reading between the magnets. Look at the move's **Hall peak** on Diagnostics, check the magnets, teach the thresholds again with some margin, then clear the fault. Open (or Close) toward that end is refused until the roof has been to the other end or the thresholds are saved ([Roof motion](../user-guide/roof-motion.md#an-end-magnet-must-be-plausible)) |
| `noEndMagnet` | The move ran past its expected time with no end magnet: the magnet has shifted or fallen off, or the speed setting is higher than the roof's. Check the magnet at that end, then the speed ([Calibration](../hardware/calibration.md#travel-and-speed)) |
| `noMovement` | The motor was driven but nothing showed the roof moving: a slow duty too low to turn it (keep it at 40 % or more), a slipping chain, or a supply that doesn't sag (a large battery): measure the sag at the slow duty and set **Movement sag** below it, or 0 to switch the check off |
| `supplyLow` at a motor start, or the open is refused for the supply | The supply dips more than 250 ms at the start or the sense divider is off: check the supply and wiring first; `supplyVolts` of 0 means the divider isn't connected |
| Open refused: weather not safe | No weather source is switched on (that counts as unsafe), SQMeter is unreachable or stale, or it says unsafe: read the reasons in the answer and the `Safety` log lines ([Safety inputs](../user-guide/safety-inputs.md)) |
| Close refused: mount not parked | N.I.N.A.'s Advanced API isn't answering, the mount isn't at park, or a park switch is open or wired the wrong way round; the reasons name which |
| "sources disagree" | N.I.N.A. and a park switch say opposite things: check the switch's wiring, that it closes at park, and N.I.N.A.'s park position |
| Open or close refused with the position unknown | Only a person can move the roof from between the magnets: use the web UI or the REST API, not N.I.N.A. or MQTT |
| The roof doesn't close by itself | The weather hasn't been unsafe long enough yet (the [weather hold](../user-guide/close-on-unsafe.md#the-weather-hold), 60 s; rain and a failed rain sensor skip it), a fault other than a Hall rail one is latched, the person pressed Stop (it stands down until closed or 10 minutes of safe weather), or the mount isn't parked or N.I.N.A. can't be reached: the alert says which ([Close on unsafe weather](../user-guide/close-on-unsafe.md#alerts)). An unknown position no longer stops it: it closes slowly to the first magnet |
| A restart, upload or WiFi change answers `409` | The roof is moving, a close is waiting, or the automatic close is working; try again once it has closed ([Roof motion](../user-guide/roof-motion.md#while-the-roof-moves)) |
| Open answers `409` `hotspot` | The setup hotspot is on; the roof can't be opened while it is. Join the home network first ([First Boot](../getting-started/first-setup.md)) |
| N.I.N.A.'s Stop shows an error | A close is running in weather that isn't safe: an Alpaca client can't stop it. Use the web UI's Stop ([ASCOM Alpaca](../user-guide/alpaca.md#stop-from-nina-in-bad-weather)) |

---

## Serial Monitor Garbled

Baud rate must be `115200`. In PlatformIO:

```bash
pio device monitor --baud 115200
```

---

## Resetting Everything

Nuclear option — clears firmware, filesystem, and NVS (WiFi config, all settings):

```bash
esptool.py --chip esp32 --port PORT erase_flash
```

Then flash the release's USB package ([Flashing](../getting-started/flashing.md)); the device starts with the setup hotspot.
