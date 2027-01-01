---
description: "RoofRoof's ASCOM Alpaca Dome and its read-only Switch: how N.I.N.A. finds them, what each member does, why a command is refused, how to keep a sequence from slewing under a part-open roof, and how a stop from N.I.N.A. works with closing in bad weather."
---

# ASCOM Alpaca

RoofRoof speaks ASCOM Alpaca directly - no separate bridge or Windows driver. N.I.N.A. and other Alpaca clients find the device on the network and connect straight to its IP address.

The device offers two Alpaca devices: the roof, as a **Dome** with a shutter and nothing else, and a read-only **Switch** that says whether the telescope may move ([The Switch: Mount may move](#the-switch-mount-may-move)). An imaging app can open the roof, close it, stop it and see whether it is open, closed or moving. Every Alpaca command goes through the **same checks as the web UI's** buttons: the roof opens only while the weather is safe and closes only onto a confirmed park. An imaging app can do less than a person at the web UI: it can't move a roof whose position is unknown, and it can't clear a fault.

!!! warning "Alpaca has no password"
    ASCOM Alpaca has no login, so anything on your network can send the roof Alpaca commands while Alpaca is on. The safety rules still apply to every command, but keep the device on a trusted network and never expose it to the internet ([Security](security.md)).

---

## N.I.N.A. opens and closes the roof

In normal use the roof is opened and closed by your imaging app's sequence, not by RoofRoof: N.I.N.A. opens it over the Alpaca Dome at the start of the night (**Open dome shutter**) and closes it at the end (**Close dome shutter**). RoofRoof is the failsafe behind the sequence: it refuses anything the safety rules don't allow, whoever asks, and it parks the mount and closes the roof by itself only when the weather turns unsafe ([Close on unsafe weather](close-on-unsafe.md)) or, if you choose, when the sun comes up. It never opens the roof by itself.

Alpaca is **off** on a new device and after an update, because it has no login and can move the roof: turn it on once the roof is commissioned and the device is on your trusted network. To set it up:

1. Turn Alpaca on: **Settings → Network → ASCOM Alpaca → Serve Alpaca**, then **Save** and restart when asked ([Enabling Alpaca support](#enabling-alpaca-support)). While it is off, **Settings → Roof → Automatic close** says imaging apps can't open or close the roof, with a button that takes you there.
2. Add the roof in N.I.N.A. as a Dome ([Adding the roof in N.I.N.A.](#adding-the-roof-in-nina)).
3. Put **Open dome shutter** and **Close dome shutter** in your sequence. An open is refused while the weather isn't safe, and an open or a close is refused unless the mount is confirmed parked. Park the mount before either, or let RoofRoof ask: with N.I.N.A.'s address set and **Ask N.I.N.A. to park** on ([Park rule](safety-inputs.md#park)), a command sent while the mount isn't parked succeeds at once and waits ([The park wait](#the-park-wait)).
4. Add **Park scope** before **Open dome shutter** at the start of the night and before **Close dome shutter** at the end, so the roof never has to wait. The sequence's own park is still the normal way; the wait is the safety net.

!!! danger "The telescope moves only with the roof at an end"
    With the roof anywhere between its closed and open magnets (stopped part-way, moving, position unknown, a fault), a slew, a park or an unpark hits the roof's beams. RoofRoof never asks N.I.N.A. to park then, and your sequence must not slew either: see [Hardening your N.I.N.A. sequence](#hardening-your-nina-sequence).

## Enabling Alpaca support

1. Open the web UI and go to **Settings → Network**.
2. In the **ASCOM Alpaca** card, turn on **Serve Alpaca**.
3. **Save**.
4. When asked, restart the device: the UDP discovery listener that N.I.N.A. uses to find the device only starts at boot.

Alpaca support is off by default. Turning it on lets imaging apps open, close and stop the roof.

## Adding the roof in N.I.N.A.

1. In N.I.N.A., go to **Equipment → Dome**.
2. Open the device list and pick **RoofRoof** under the Alpaca devices (N.I.N.A. finds it by discovery). If it isn't listed, see [If discovery doesn't find the device](#if-discovery-doesnt-find-the-device).
3. **Connect**. The shutter state shows as Open, Closed, Opening, Closing or Error.
4. Use N.I.N.A.'s Open and Close shutter buttons, or the **Open dome shutter** and **Close dome shutter** instructions in a sequence. N.I.N.A.'s Stop button stops the roof. The device is listed as **RoofRoof**; its driver information reads `RoofRoof v<firmware version>` and its description `Roll-off roof, shutter only` (with a prefix in bench mode, in the demo and while a [test box](test-box.md) bypass is in effect).

N.I.N.A.'s **Setup** button opens the device's Settings page.

To add the Switch, go to **Equipment → Switch**, pick **RoofRoof** under the Alpaca devices and **Connect**. Its three switches show as read-only gauges. N.I.N.A. connects one Switch device at a time: if you already use another switch hub (a power box, say), the sequence can still gate on the Dome's shutter state instead ([Hardening your N.I.N.A. sequence](#hardening-your-nina-sequence)).

---

## What the Dome does

| Member | What it does |
|---|---|
| `OpenShutter` | Opens the roof, through the same checks as the web UI's Open, which include the weather and the mount's park. Returns at once; progress shows in `ShutterStatus`. Already open is success. If only the park refuses it and N.I.N.A. can be asked, it succeeds and the roof waits for the park ([The park wait](#the-park-wait)). Needs a connected client. Refused while the roof is closing, a close is waiting, or a close was stopped part-way: an imaging app can't reverse a close. Refused while the automatic close is still armed after unsafe weather (the weather hold hasn't cleared): it would close the roof again at once. |
| `CloseShutter` | Closes the roof, through the same checks as the web UI's Close. Returns at once. Already closed is success. Needs a connected client. A close that has to wait for an upload or an MQTT connect to stop, or for the mount to park, succeeds and shows as closing. |
| `AbortSlew` | Stops the roof at once, keeping its position estimate (the roof's Stop, not its Abort), connected or not. It can't stop a close while the weather isn't safe (below). |
| `ShutterStatus` | 0 open, 1 closed, 2 opening, 3 closing, 4 error (below). |
| `Slewing` | True while the roof is opening or closing, or a command is waiting to start (for an upload or MQTT connect, or for the park). |
| `CanSetShutter` | True. |
| Every other `Can...` | False. |
| `Slaved` | False; setting it false is accepted, true is not implemented. |
| `Altitude`, `Azimuth`, `AtHome`, `AtPark`, `FindHome`, `Park`, `SetPark`, `SlewToAltitude`, `SlewToAzimuth`, `SyncToAzimuth` | Not implemented: the roof has no azimuth, altitude, home or park of its own. The mount's park is N.I.N.A.'s. |
| `DeviceState` | `ShutterStatus`, `Slewing` and `TimeStamp` (once the clock is set). |

The device is `Dome` number 0, interface version 3, with the `UniqueID` `roofroof-<MAC>-dome-0`, which doesn't change across restarts and updates.

### Shutter state

| The roof | `ShutterStatus` |
|---|---|
| At the closed magnet | Closed (1) |
| At the open magnet | Open (0) |
| Opening | Opening (2) |
| Closing, or a close waiting to start | Closing (3) |
| An open or close waiting for the mount to park | Opening (2) or Closing (3), with `Slewing` true |
| A park wait that failed (it ran out of time or another check refused the command), until the next command | Error (4) |
| A park wait called off by a stop or by the automatic close | Where the roof is: Closed (1) for a waiting open, Open (0) for a waiting close |
| Stopped part-way, position unknown, a fault latched, or the roof controller not running | Error (4) |

An accepted `OpenShutter` or `CloseShutter` reads Opening or Closing from the moment it returns, also while it waits to start, as ASCOM asks of an asynchronous operation: N.I.N.A.'s **Open dome shutter** reads `ShutterStatus` once about a second after the call and fails if it still reads closed. `Slewing` is true meanwhile (ASCOM: a move has been asked for and hasn't finished). If the move then doesn't happen, `ShutterStatus` says so at once: where the roof is, or Error after a failed wait, so a waiting N.I.N.A. stops honestly instead of timing out. An open RoofRoof won't carry out is refused at the call with the reason (below), never accepted and dropped (spec 052).

Only the closed magnet reads as closed, and only the open magnet as open: an app waiting for "open" never starts slewing the mount under a part-open roof. A roof stopped part-way reads as error; an app that wants it closed can still close it. `ShutterStatus` Open (0) is therefore the Dome's own form of "the telescope may move" while the roof is open.

---

## The Switch: Mount may move

The **Switch** is Alpaca `Switch` number 0, interface version 3, `UniqueID` `roofroof-<MAC>-switch-0`, named **RoofRoof** with the description `Roll-off roof position for the telescope, read-only`. It has three read-only boolean switches, always in this order (the order is the switch `Id` N.I.N.A. keeps):

| Id | Name | True when |
|---|---|---|
| 0 | `Mount may move` | The roof is at rest on its closed magnet or its open magnet. False part-open, moving, position unknown, a fault latched, or the roof controller not running: a slew, park or unpark would hit the beams. |
| 1 | `Roof fully open` | The roof is at rest on its open magnet. |
| 2 | `Roof fully closed` | The roof is at rest on its closed magnet. |

`GetSwitch` reads true or false; `GetSwitchValue` reads 1 or 0 (`MinSwitchValue` 0, `MaxSwitchValue` 1, `SwitchStep` 1). `CanWrite` and `CanAsync` are false: `SetSwitch`, `SetSwitchValue`, `SetSwitchName`, `SetAsync`, `SetAsyncValue` and `CancelAsync` return NotImplemented (`1024`), so no client can change what the roof decides. An `Id` outside 0-2 returns InvalidValue (`1025`). `DeviceState` lists `GetSwitch0`-`2`, `GetSwitchValue0`-`2`, `StateChangeComplete0`-`2` (always true) and `TimeStamp`. With Alpaca off, every read returns NotConnected like the Dome's.

The same fact shows on the dashboard's Roof card as the **Telescope** row (**May move** or **Keep still**).

## Hardening your N.I.N.A. sequence

RoofRoof keeps its own moves safe: it never asks N.I.N.A. to park unless the roof is at an end, and with the roof stopped part-way and the mount not parked it moves neither, raising the critical alert **Roof not at an end: mount not parked** until a person checks ([Close on unsafe weather](close-on-unsafe.md#the-telescope-moves-only-with-the-roof-at-an-end)). It can't stop N.I.N.A.'s own slews, so the sequence should check before each one:

1. **Before Unpark, Slew, Center, Plate solve and slew, and a Meridian flip**, check that the telescope may move: the Switch `Mount may move` is on (N.I.N.A.'s Switch instructions, or an expression on the switch's value with the Sequencer Powerups plugin), or the Dome's shutter is **Open** (`ShutterStatus` 0). If not, stop the sequence (or wait, below) instead of slewing.
2. **After Open Dome Shutter**, wait until the roof is fully open before Unpark: loop "wait until `Roof fully open` is on" (or `ShutterStatus` is Open) with a timeout longer than a full open, then stop the sequence if it times out. `Open Dome Shutter` can return while the roof is still moving or waiting for the park ([The park wait](#the-park-wait)).
3. **Never Park** (and never let a trigger park) while the roof isn't at an end. At the end of the night, Park first, then **Close Dome Shutter**, as usual: the roof is open then.
4. **Meridian flip and autofocus triggers** slew too: gate them, or the whole target block, on the same check.
5. Give N.I.N.A.'s dome shutter timeout more than the park wait limit and a full move, so it waits for the roof rather than giving up and moving on.

A roof that stops part-way in the night (a person's Stop, a fault, a power cut) then leaves `Mount may move` off and `ShutterStatus` at Error: a sequence built this way stops instead of slewing into the beams.

---

## When a command is refused

A refused open or close changes nothing and returns ASCOM's **InvalidOperation** error (`1035`, `0x40B`) with the reason, which N.I.N.A. shows. The reasons are the same as the web UI's:

| Reason | Example message | What to do |
|---|---|---|
| Weather not safe (open) | `Weather not safe: unsafe: rain` | Wait for the weather. An imaging app has no override; a person at the web UI can confirm one only while SQMeter alone says unsafe ([Safety inputs](safety-inputs.md)). |
| Daylight (open) | `Daylight: Sun 3.2° ≥ 0.0°` | The daylight failsafe is on "Alert and close" and the sun is up. Wait for the sun to go down, or set the mode to Alert or Off ([Daylight failsafe](close-on-unsafe.md#daylight-failsafe)). |
| Mount not parked (open or close) | `Mount not parked: park not confirmed (N.I.N.A. not responding): no N.I.N.A. address to ask for the park: park the mount, or set N.I.N.A.'s address` | Park the mount; check the [park rule](safety-inputs.md#park). When the message ends by saying N.I.N.A. can't be asked (no address, or **Ask N.I.N.A. to park** off), the command couldn't wait. |
| Position unknown | `Position unknown: only a person can move the roof` | Move the roof to a magnet from the web UI ([Roof motion](roof-motion.md)). |
| A fault is latched | `A fault is latched: a person must clear it first: No target magnet after 61.0 s >= 60.0 s timeout` | Find the cause, then clear the fault in the web UI. |
| Supply low | `Supply 10.9 V < 11.5 V` | Check the 12 V supply. |
| Closing (open) | `The roof is closing or was stopped while closing: an imaging app can't reverse a close` | Let it close, or open it from the web UI. |
| The automatic close is armed (open) | `Weather hold: 42 s left. The automatic close is still armed after unsafe weather and would close the roof again at once: an imaging app can't open it until the weather has been safe for 60 s` | Wait the seconds it names and send the open again (a sequence's retry or a short wait before **Open dome shutter**). After unsafe weather the [weather hold](close-on-unsafe.md) stays fired until the weather has been safe for the hold's length; an open accepted meanwhile would be closed again within a second. |
| Closing in bad weather or daylight (stop) | `The roof is closing and the weather isn't safe (unsafe: rain): an imaging app can't stop it (Stop in the web UI can)`; in daylight: `The roof is closing in daylight (Sun 3.2° ≥ 0.0°): ... can't stop it ...` | Use Stop in the web UI if the roof must not close. |
| Busy | `An upload is being written: try again in a moment` | Wait for the upload or restart to finish. |
| Not connected | ASCOM NotConnected (`1031`): `Not connected: connect to the Dome first` | Connect first. |
| Alpaca off | NotConnected: `Alpaca support is disabled in device settings`, for every Dome command including Stop | Turn Alpaca on, or use the web UI. |

Disconnecting, or an imaging app that goes quiet, never stops or starts a move: a move has its own time limit and magnet checks in the roof's motion logic, and stopping a close half-way would leave the roof neither open nor closed. The [imaging-app alerts](alerts.md#the-imaging-app) tell you when an app has gone quiet.

## The park wait

An open or close refused only because the mount isn't confirmed parked doesn't fail when RoofRoof can ask N.I.N.A. to park (an address is set and **Ask N.I.N.A. to park** is on). `OpenShutter` or `CloseShutter` succeeds at once, `ShutterStatus` reads Opening or Closing and `Slewing` is true, while RoofRoof asks N.I.N.A. to park the mount (again every park request gap), and runs the command once the park has held for the park hold time, through every check again. If another check refuses it meanwhile, a stop or a new command arrives, or the park wait limit passes (**Settings → Roof → Mount park → Park time limit**, 240 seconds by default, with the critical "mount not parked" alert), the wait ends and `ShutterStatus` reads **Error** until N.I.N.A.'s next command. The roof never moves while the park is unconfirmed, and an imaging app can't override it. A park is a slew, so a command waits (and asks) only with the roof at an end: with the roof stopped part-way or its position unknown it is refused for the park with the reason `Roof part-open (42 %) with the mount not parked: moving the roof or the telescope would hit the beams. A person must check. N.I.N.A. was not asked to park`, and a wait whose roof leaves its end (a person's jog) ends the same way. A person may confirm a close without the park in the web UI ([Dashboard](dashboard.md#open-close-and-stop)).

While a person's override is in effect the **Description** starts with "CHECKS OVERRIDDEN:". After a failed wait it starts with "Last move not run:" and the reason, so N.I.N.A. can show why. Set N.I.N.A.'s dome shutter timeout longer than the park wait limit, so N.I.N.A. waits for the park instead of giving up first. N.I.N.A.'s own "park the mount before the shutter moves" option works alongside: whichever parks the mount, the wait sees the park and the roof moves. RoofRoof never asks for the park while the mount is slewing (N.I.N.A.'s API would stop a park under way to start a new one): it waits for the slew to end, sends nothing if the mount is then parked, and asks once otherwise ([A park request never stops a slew](close-on-unsafe.md#a-park-request-never-stops-a-slew)). The same command sent again while it waits joins the wait; the automatic close calls off a waiting open.

Set the sequence's wait for the shutter to be at least as long as the park wait limit, so N.I.N.A. doesn't give up on a roof that is still waiting.

## Stop from N.I.N.A. in bad weather

Alpaca has no password, so nothing an imaging app sends may call off or hold up the [close on unsafe weather](close-on-unsafe.md). While the roof is closing (or a close is waiting to start) and the weather isn't safe (or the sun is up with the [daylight failsafe](close-on-unsafe.md#daylight-failsafe) on "Alert and close"), N.I.N.A.'s Stop (`AbortSlew`) is **refused** with a message saying so, whoever started the close, and the roof carries on closing onto the parked mount. If the roof must not close (someone at the roof), press **Stop in the web UI**: it works on every page, and a person's stop stands the automatic close down until the roof is opened or closed or the weather has been safe for the safe spell to re-arm (10 minutes by default). N.I.N.A.'s Stop works as usual for every other move, and it ends a park wait; it never counts as a person's stop.

If you are often at the roof with N.I.N.A. to hand, you can turn on **Settings → Roof → Automatic close → Remote Stop calls off a close**. N.I.N.A.'s Stop (and an MQTT stop) during such a close is then accepted and counts exactly as a person's: the roof stops, the automatic close stands down, and the critical alert **Automatic close stopped** goes out with its reminders, so the roof is never left open in bad weather without one. It is off by default. The Alpaca connection is not a safeguard: ASCOM asks for it, but it is one setting for the whole server; the roof's own checks are what protect it.

<!-- diagram: DIA-18
sources: lib/AlpacaLogic/src/AlpacaDome.cpp lib/AlpacaLogic/src/AlpacaSwitch.cpp lib/AlpacaLogic/src/AlpacaRouter.cpp lib/RoofIoLogic/src/DomeBridge.cpp src/WebServerAlpaca.cpp#WebServer::AlpacaBackend::domeCommand
blocking: true
fingerprint: 9e56f5e050edf664
-->
<figure class="diagram" markdown>

```mermaid
sequenceDiagram
    accTitle: An imaging app drives the roof's Dome
    accDescr: The app finds RoofRoof by UDP discovery and lists its Dome and its read-only Switch. It connects. OpenShutter goes through the same weather and park checks (and is refused while the roof is closing), and CloseShutter through the same park check, as the web UI's buttons; a refused command returns InvalidOperation with the reason and nothing moves, an accepted one returns at once and the app polls ShutterStatus until open or closed. When only the park refuses a command and N.I.N.A. can be asked, it is accepted too and waits for the park, ShutterStatus reading opening or closing, and reads error if the wait fails. Open and close need a connected client. AbortSlew stops the roof at once, connected or not, except a close while the weather isn't safe, which it can't stop; it is never a person's stop.
    participant A as Imaging app
    participant R as RoofRoof (Alpaca)
    participant C as Roof control
    A->>R: UDP "alpacadiscovery1" to port 32227
    R-->>A: AlpacaPort 80
    A->>R: GET /management/v1/configureddevices
    R-->>A: Dome 0 and Switch 0, both "RoofRoof"
    A->>R: PUT connected=true
    A->>R: PUT openshutter
    R->>C: open, origin client: weather and park gates, motion checks
    alt refused (unsafe, unknown position, fault, supply, no way to ask for the park, the roof not at an end)
        C-->>R: refused with the reason
        R-->>A: InvalidOperation and the reason, nothing moves
    else only the park refuses, N.I.N.A. can be asked and the roof is at an end
        C-->>R: waiting for the park
        R-->>A: OK at once
        loop until the park holds, or the wait fails
            A->>R: GET shutterstatus
            R-->>A: opening, or error after a failed wait
        end
    else accepted
        C-->>R: opening
        R-->>A: OK at once
        loop until open
            A->>R: GET shutterstatus
            R-->>A: opening, then open
        end
    end
    A->>R: PUT closeshutter
    R->>C: close, origin client: park gate, interlock throughout
    C-->>R: closing, or waiting for the park, or refused: no way to ask for the park
    A->>R: PUT abortslew (connected or not)
    R->>C: stop, origin client (never a person's stop)
    alt a close under way and the weather not safe
        C-->>R: refused: use Stop in the web UI
        R-->>A: InvalidOperation, the close carries on
    else any other move
        C-->>R: motor off
        R-->>A: OK
    end
```

<figcaption>An imaging app and the roof's Dome: every command goes through the roof's own checks.</figcaption>
</figure>

??? info "Diagram in words"

    1. The app broadcasts `alpacadiscovery1` on UDP port 32227; RoofRoof answers `{"AlpacaPort": 80}` (only when **Serve Alpaca** was on when it started).
    2. The app lists the configured devices and finds two: Dome 0 and Switch 0 (read-only, "Mount may move"), both "RoofRoof".
    3. It connects. Open and close are refused with NotConnected until it has.
    4. `OpenShutter` goes to the roof control with the client origin, through the weather and park checks and the motion checks. A refusal comes back as InvalidOperation with the reason, and nothing moves. An accepted open returns at once; the app polls `ShutterStatus` until it reads open. If only the park refuses it, N.I.N.A. can be asked and the roof is at an end, it is accepted and waits for the park (`ShutterStatus` opening); a failed wait reads error until the next command. With the roof between its ends no park is asked for (a slew would hit the beams): the command is refused.
    5. An open while the roof is closing, a close is waiting, or a close was stopped part-way, is refused: an imaging app can't reverse a close. `CloseShutter` goes through the park check at the start, and the park is re-checked on every control step while closing. A mount that isn't confirmed parked makes the close wait for the park when N.I.N.A. can be asked, and refuses it when not.
    6. `AbortSlew` stops the roof at once, connected or not, except a close while the weather isn't safe, whoever started it: that is refused with InvalidOperation and the close carries on (Stop in the web UI can stop it). It is never a person's stop.

---

## Test box

While a [test box](test-box.md) bypass is in effect, the Dome's description starts `TEST BOX (bypassed: park check, weather check, daylight close): `, naming the bypasses in effect, so an imaging app's device list shows it.

## ConformU

The Dome and the Switch are checked with ASCOM **ConformU** (conformance and the Alpaca protocol check) on every change, against a desktop simulator that runs the same Alpaca code and the same roof logic with a simulated roof. It must pass with no errors, issues or configuration alerts.

!!! danger "ConformU moves the roof"
    ConformU opens and closes the shutter, and calls Stop, as part of its checks. Run it against a real RoofRoof only with the motor disconnected or with a person at the roof, ready to stop it.

---

## Alpaca page

The web UI's **Alpaca** page shows the Alpaca server's state and the host and port to use when adding the server manually (port `80`, discovery on UDP `32227`). It lists the Dome and the Switch with their `UniqueID`, API base URL and live state (`ShutterStatus`, `Slewing`; the switches), and, under **Imaging app**, whether an imaging app is checking each. The demo lists both, on its simulated roof.

### If discovery doesn't find the device

- Confirm **Serve Alpaca** is on under **Settings → Network → ASCOM Alpaca** and the device has been restarted since.
- Discovery is a UDP broadcast (and, with [IPv6](ipv6.md) on, the IPv6 group `ff12::a1:2345`) - it won't cross VLANs/subnets or most VPNs; the client and the device need to be on the same local network segment.
- As a fallback, most Alpaca clients (including N.I.N.A.) let you add a server manually by IP:port instead of relying on discovery - use the device's IP and port `80`.

---

## Imaging-app alerts

The device notices when an imaging app stops checking the Dome, comes back, or disconnects, and alerts can be sent only while one is connected - see [Alerts](alerts.md#the-imaging-app).

## Reference

See the [REST API reference](../api/rest.md#ascom-alpaca-api) for the Alpaca routes and the [ASCOM Alpaca API spec](https://ascom-standards.org/api/) for the response envelope and standard error codes.
