---
description: "How RoofRoof decides when and how the roof moves: its states, the open, close, stop and abort commands, the speed profile, the timeouts, every motion fault and the fault lock-out."
---

# Roof motion

This page explains how the controller decides when and how the roof moves. The decisions live in
`lib/RoofLogic` (the motion) and `lib/RoofIoLogic` (the hardware layer), and are covered by tests.
The roof moves on a person's command from the dashboard's [Roof card](dashboard.md#roof) or the [REST API](../api/rest.md#roof), on an imaging
app's through the [Alpaca Dome](alpaca.md), on [MQTT roof commands](mqtt.md#roof-commands) when
they are switched on, and closes by itself when the weather turns unsafe
([Close on unsafe weather](close-on-unsafe.md)). Wire the
board from [Wiring](../hardware/wiring.md) and set the Hall thresholds with
[Calibration](../hardware/calibration.md) before the first move.

!!! warning "Motion safety"
    The roof is moved by a motor strong enough to damage a telescope. The rules below are the
    controller's guarantees, but the first moves on a new roof must be watched by a person at the
    roof, ready to cut the power.

---

## Where the roof is

The controller knows where the roof is in only two ways:

- **At a magnet.** One Hall sensor reads two magnets, one at each end. A reading at or above the
  high threshold is the magnet of the end set as "high"; a reading at or below the low threshold is
  the other end's. The reading must be the same three times in a row before it counts, and leaving
  a magnet needs the reading 40 counts past its threshold, so noise can't make it flicker.
- **Estimated from time.** During a move from a known end, the position is estimated from the time
  driven and the duty, at the speed you set. The estimate decides where to slow down and whether
  an end magnet can be believed (below): the magnet ends the move.

### An end magnet must be plausible

A stray field, a magnet that has shifted or a threshold taught too close to the reading between
the magnets can make the end's level appear part-way. Taken as the end, the roof would report open
(and Alpaca `ShutterOpen`) while it is a third open. So, for a move from a known position, the
target's magnet counts only once the estimate has covered **End believed from**
(`roof.endPlausiblePercent`, default 80 %) of the travel toward that end. Read earlier:

1. The move goes on at the slow duty toward that end. The state stays **Opening** or **Closing**.
2. It is accepted once the reading has lasted a second and either the estimate reaches the
   plausible point, or the reading is **clearly at the magnet** (past its threshold by half the gap
   between the two thresholds).
3. If the reading goes away, or isn't accepted within 5 s, the roof stops with the fault
   `endTooEarly` ("End too early: magnet or sensor problem"), the position unknown, and the
   critical **Roof needs a person** alert.

Afterwards (also after a Stop or a reversal while the reading was held) that end's magnet doesn't
place the roof, and Open (or Close) toward it is refused until the roof has reached the other end
or the Hall thresholds are saved again (a teach or calibration). Check the magnets and teach the
thresholds again. A move from an unknown position has no estimate: it stops at the first magnet as
before, and the log says the end wasn't checked. Calibration legs and jogs measure, so they stop at
the first magnet too. The **Diagnostics** move summary shows the **Hall peak**: the reading furthest
from the start, when and where it was.

Everything else is **unknown**: after a start-up between the magnets, after an abort part-way,
after a fault, and when the reading leaves a magnet while the roof is at rest.

## States

| State | Meaning |
|---|---|
| `closed` | The closed magnet is read |
| `open` | The open magnet is read |
| `opening`, `closing` | A move is under way (including the half-second pause before the motor starts) |
| `stopped` | Stopped part-way; the position is the estimate |
| `unknown` | Between the magnets with no estimate |
| `error` | A fault is latched; nothing moves until a person clears it (the exceptions, both after a Hall rail fault: a [blind close](#blind-close) and a person's [nudge without the Hall sensor](#nudging-without-the-hall-sensor)) |

<!-- diagram: DIA-21
sources: lib/RoofLogic/src/RoofController.cpp lib/RoofLogic/src/RoofControllerStep.cpp lib/RoofLogic/include/RoofTypes.h
blocking: true
fingerprint: 02d1d6eb5b9a011e
-->
<figure class="diagram" markdown>

```mermaid
stateDiagram-v2
    accTitle: The roof's states
    accDescr: The roof starts closed or open when a magnet is read, otherwise unknown. Open and close commands start opening or closing; reaching the target magnet ends the move at that end, but only where the position estimate makes it plausible: read too early, the move goes on slowly and ends at that end once it is plausible or clearly at the magnet, or in error (end too early). A stop while such a reading is held gives unknown. Stop part-way gives stopped, which can carry on in either direction. Abort part-way gives unknown, from which only a person's command, or the automatic close towards closed, moves the roof, slowly, to the first magnet. With a Hall rail fault latched, the automatic close alone may also drive towards closed once on time alone (a blind close), which ends in error again; a person may nudge it either way on time alone, only while holding a button (a blind jog), which ends in error again too. With the sensor working, a person may also jog past the magnets (an override); the roof is then unknown, even at a magnet, until a move reaches one. Any fault from any state gives error, which only a person can clear (a Hall rail fault latched at rest clears itself after a minute of good readings).
    [*] --> Closed: closed magnet read
    [*] --> Open: open magnet read
    [*] --> Unknown: no magnet read
    Closed --> Opening: open
    Open --> Closing: close
    Stopped --> Opening: open
    Stopped --> Closing: close
    Unknown --> Opening: open, by a person only (slow)
    Unknown --> Closing: close, by a person or the automatic close (slow)
    Error --> Closing: blind close, the automatic close only, Hall rail fault latched (slow, on time alone)
    Closing --> Error: the blind close ends (limit, stall or fault); the Hall fault stays latched
    Error --> Opening: a person's blind jog, Hall rail fault latched (slow, on time alone, while held)
    Opening --> Error: the blind jog ends (let go, limit, stall or fault); the Hall fault stays latched
    Opening --> Open: open magnet read where the estimate allows it
    Closing --> Closed: closed magnet read where the estimate allows it
    Opening --> Opening: open magnet read too early (held at the slow duty)
    Closing --> Closing: closed magnet read too early (held at the slow duty)
    Opening --> Unknown: stop while an early end reading is held
    Closing --> Unknown: stop while an early end reading is held
    Opening --> Closing: close (motor off for the dead time first)
    Closing --> Opening: open (motor off for the dead time first)
    Opening --> Stopped: stop part-way
    Closing --> Stopped: stop part-way
    Opening --> Unknown: abort part-way
    Closing --> Unknown: abort part-way
    Open --> Unknown: magnet lost at rest
    Closed --> Unknown: magnet lost at rest
    Stopped --> Unknown: new settings
    Opening --> Error: fault (end too early, no end magnet where expected, no movement included)
    Closing --> Error: fault (end too early, no end magnet where expected, no movement included)
    Error --> Unknown: a person clears it (or the end, at a magnet)
    Error --> Unknown: Hall rail fault at rest, a minute of good readings
```

<figcaption>The roof's states. Any state can go to error on a Hall sensor fault or a fault raised from outside. A <a href="../calibration-run/">calibration run</a>'s legs and a person's <a href="../calibration-run/#teach-the-ends">jog</a> are opening and closing moves too; a jog keeps no estimate, so one that stops part-way (let go, or not renewed) leaves the roof unknown.</figcaption>
</figure>

??? info "Diagram in words"

    1. At start-up the roof is `closed` or `open` if a magnet is read, otherwise `unknown`.
    2. Open and close start `opening` or `closing`. Reading the target magnet ends the move at that end, where the position estimate makes it plausible. Read [too early](#an-end-magnet-must-be-plausible), the move stays `opening` or `closing` at the slow duty and ends at that end once plausible or clearly at the magnet, or in `error` (`endTooEarly`); a stop meanwhile gives `unknown`. A move that runs past its expected time without its magnet (`noEndMagnet`), or shows no sign of moving (`noMovement`), ends in `error` too.
    3. A command for the other direction during a move switches the motor off for half a second, then turns it the other way. The same half-second pause comes before the first drive after start-up.
    4. Stop part-way gives `stopped`, with the estimated position; open or close carries on from there.
    5. Abort part-way gives `unknown`. From `unknown`, only a person's open moves the roof (never an imaging app's, MQTT's or the automatic close's); a close may come from a person or from the [automatic close](close-on-unsafe.md#closing-when-the-position-is-unknown), at the slow duty, stopping at the first magnet.
    6. A magnet lost while the roof is at rest makes it `unknown`; a magnet read at rest makes it that end. New settings while `stopped` make it `unknown`, since the estimate used the old ones.
    7. Two moves start from `error`, both with a Hall rail fault latched and nothing else wrong, and both end in `error` again, still with the Hall fault: a [blind close](#blind-close), where the automatic close drives towards closed at the slow duty on time alone, and a person's [blind jog](#nudging-without-the-hall-sensor), either way at the slow duty, only while the button is held. Any fault, from any state, gives `error`. Only a person can clear it, except a Hall rail fault latched with the roof at rest, which clears itself after a minute of good readings at rest; the roof is then at the end whose magnet is read, or `unknown`.
    8. A person's jog that [overrides the end magnets](#overriding-the-end-magnets) is an `opening` or `closing` move that doesn't stop at a magnet; it ends in `unknown`, even at a magnet, until a move reaches one or new roof settings are saved.
    9. A [calibration run](calibration-run.md)'s legs are `opening` and `closing` moves that a person starts: each stops at the first magnet after leaving its start magnet (whichever end the polarity setting names), at its time limit, or on a fault; the park interlock watches every leg; a stop part-way gives `stopped` or `unknown` as above.

## Commands

| Command | What it does |
|---|---|
| Open, Close | Start a move. Refused, with the reason, while a fault is latched, while the Hall reading hasn't settled, while the supply is below its minimum (with the voltage and the limit) or can't be read, while current sense is on and gives no reading, and while the settings are invalid. With the position unknown, an Open is refused unless a person asked (a command from the web UI, not an imaging app over [Alpaca](alpaca.md), an [MQTT command](mqtt.md#roof-commands) or the automatic close), and a Close is also accepted from the [automatic close](close-on-unsafe.md#closing-when-the-position-is-unknown), slowly to the first magnet. Asking for the end the roof is already at, or the move already under way, changes nothing. |
| Stop | Motor off at once; the estimate is kept (`stopped`). Always accepted by the motion logic; an imaging app's or MQTT's stop is refused before it while a close runs or waits in weather that isn't safe ([Close on unsafe weather](close-on-unsafe.md)). |
| Abort | Motor off at once; part-way, the position becomes unknown. With no move under way it changes nothing. Always accepted. |
| Clear fault | Only a person can clear a fault, from the web UI; Alpaca and MQTT have no way to. A restart never clears one. A Hall rail fault latched with the roof at rest clears itself after a minute of good readings. |

## The speed profile

A move from a known end starts at the **slow duty** and rises in a straight line to the **top
duty** over the **ramp-up** time. Near the end it slows down: within the distance the roof covers
at the top duty in the **ramp-down** time, the duty falls toward the slow duty as the estimate gets
closer. Once the estimate says the roof has arrived, the motor carries on at the slow duty until
the magnet is read. A move from an unknown position runs at the slow duty all the way, and so does a blind close.

The duty never goes above the top duty, and never above the slow duty when the position is unknown.
Between any stop and the next start the motor stays off for half a second, so a change of direction
always goes through stop. The pause is timed by the controller's own control loop, never by the
time a command arrived, and it also applies after start-up.

## Timeouts and faults

Every move has a hard timeout: the time the profile needs for the distance to go, plus the
**timeout margin**. A move from an unknown position gets the whole travel at the slow duty, plus 25 %
while the slow speed is only worked out from the duty (10 % once it is measured), plus the margin: a
motor at a low duty runs slower than its share of full speed (a roof at 35 % ran at 30 % of it, and
timed out 3 s short of its magnet when the limit had no allowance). The speed at the slow duty is `roof.slowSpeedMmPerSecond`, measured by the
[calibration run](calibration-run.md), and counts only while the slow duty is still the one it was
measured at (`roof.slowSpeedDutyPercent`); until it is measured (0), or after the slow duty changes, the speed is taken as proportional
to the duty, which a heavy roof's motor is not, so run the calibration before relying on moves from
an unknown position. The clock starts when the motor starts.

**Settings → Roof → Travel and time limits** shows both limits as the device works them out from
the values as you type them. With the defaults (1850 mm at 38 mm/s, 15 s margin) a full move is
allowed about 66 s: a roof that is longer or slower than that faults `timeout` ("No target magnet
after ...") on every move until travel and speed fit it. The [calibration run](calibration-run.md)
measures them; until it has, the **Roof setup** stages and the note under travel and speed say the
limits are still the defaults, and a `timeout` fault's "?" says where its limit came from.

Any of these stops the motor on the spot, switches the driver off and **locks out motion** until a
person clears it. Each records what was measured and the limit it broke.

| Fault | When |
|---|---|
| `timeout` | No target magnet within the move's timeout (with current sense off, this is how a jam is caught) |
| `didNotLeave` | A move from a magnet still on it after the **leave time** (jammed at the end, or the motor wired backwards) |
| `wrongMagnet` | The other end's magnet is read, or the start magnet again more than a second after leaving it (or after the leave time). Back on it sooner counts as not yet left: noise as the reading crossed the threshold |
| `hallRail` | Three of the last eight Hall readings at either end of its range: 400 counts or below (lower than the sensor can read through its divider: a lost 5 V or ground) or 4065 or above (sensor disconnected, shorted or an intermittent connector), moving or not. One latched **while moving** stops the motor and waits for a person to **Clear fault**. One latched **with the roof at rest** clears itself after a minute of good readings with the roof still at rest (any move, or a rail reading in that minute, starts it again), and the position is then read from the Hall afresh: at a magnet the roof is closed or open, between them it is unknown and only a person moves it. **Clear fault** still works at once. The flag survives a restart (a fault stored by firmware before spec 027 waits for **Clear fault** once). A Hall rail fault also raises the critical **Roof needs a person** alert at once, whenever it happens, and repeats it while it lasts. The [fault record](#on-the-board) also remembers whether the one [blind close](#blind-close) allowed for this fault has run. A rail reading with the roof at rest in the first half second after start-up isn't judged: the sensor and the ADC settle then, and a power-up transient used to latch this fault at every boot |
| `overCurrent` | Current sense on, and the motor current at or above its limit for a quarter of a second |
| `currentUnreadable` | Current sense on, and no current reading for a quarter of a second during a move |
| `supplyLow` | The supply below its minimum, or unreadable, for a quarter of a second during a move |
| `lateStep` | Two control steps more than 200 ms apart while the motor was on |
| `driveBudget` | The motor has run toward one end, in total, for longer than the longest single move (a move from an unknown position's timeout) since a magnet was last read, for example a jammed roof stopped and restarted many times. Each direction is counted separately, so reversing once part-way never trips it. |
| `endTooEarly` | The target's magnet read before the estimate allowed it and not confirmed ([above](#an-end-magnet-must-be-plausible)). Measured: the estimated progress in percent; limit: **End believed from**. Raises **Roof needs a person** at once |
| `noEndMagnet` | A move from a known position has driven **End magnet expected by** (`roof.endOverrunPercent`, default 115 %) of its expected time, and at least 3 s more, without its magnet: the magnet has shifted or the speed setting is too high. By then the roof creeps at the slow duty, so it isn't pushed into the end stop at speed until the timeout. A roof more than about 7 % slower than its speed setting creeps long enough to reach it: run the calibration, or raise the setting. Raises **Roof needs a person** at once |
| `noMovement` | Driving showed no sign of moving for **Movement check time** (`roof.motionCheckSeconds`, default 10 s, twice that for a jog or calibration leg) after the first second: the supply never sagged by **Movement sag** (`roof.motionSagVolts`, default 0.2 V, in any reading: under load the reading is noisy and swings above and below it; judged to the 0.01 V the fault shows, so a sag that reads as the setting counts) and the Hall reading didn't change by 60 counts. The reading is flat between the magnets, so the sag is the usual sign: a moving roof sags it 0.8 to 1.1 V at full duty; a slow duty too low to turn the motor barely does. 0 V turns the check off. Raises **Roof needs a person** at once |
| `external` | Raised by the hardware layer; its `cause` says which: `watchdog` (the control task stopped stepping with the motor on), `watchdogStopped` (the watchdog timer itself stopped with the motor on), `parkInterlock` (the park confirmation was lost during a close) or `storedUnreadable` (the fault saved before a restart couldn't be read back) |

A low supply at rest does not latch a fault: open and close are refused until it recovers. A
supply reading above 16 V, or a current reading below -0.5 A, can't be right on this hardware and
is treated as unreadable.

## Blind close

With the Hall sensor itself dead, no magnet can end a move. A `hallRail` fault on its own, with
`roof.blindClose` on (the default, also after an update), the weather unsafe and the park confirmed,
lets the [automatic close](close-on-unsafe.md#blind-close-when-the-hall-sensor-has-failed) (and nothing
else: never a person, Alpaca or MQTT) drive the roof towards closed on time alone:

- the slow duty all the way, after the usual half-second dead time, for at most the move from an
  unknown position's timeout (the whole travel at the slow speed, plus its allowance, plus the margin). Running out the
  clock is not a fault;
- the supply at rest is read just before the driver switches on. After the first second (the start-up
  surge is not judged), a sag of at least `roof.blindSagVolts` (default 2.0 V, 0.5 to 6.0) held for
  500 ms is taken as a stall at the chain's end and stops the motor. A running roof sags the 12 V
  supply by about a volt (1.1 V in one measurement); a stall sags it further. Measure both on your
  roof and set the value between them ([Commissioning](../hardware/commissioning.md#stage-8-first-attended-moves-on-the-real-roof)).
  Current sense is not fitted;
- every other check still applies: the supply minimum (11.0 V for 250 ms by default), a late control
  step, the park interlock, and a Stop;
- it ends in `error` again: the Hall fault stays latched and the position stays unknown. The status
  shows `roof.blind` while it runs;
- **one blind close per fault.** The fault record remembers that it has run (it survives a restart and
  a power cut), so a board restarting in the rain doesn't drive the chain again at every boot. Clearing
  the fault allows one more.

Any other fault leaves the roof where it is, as before.

## Nudging without the Hall sensor

A dead Hall sensor is exactly when a person needs to move the roof by hand, so a person's
[jog](calibration-run.md#teach-the-ends) still works then. With a `hallRail` fault on its own (or, in
the first moments after start-up, a Hall reading at a rail or not yet settled), **Hold to open** and
**Hold to close** on the Calibrate page and in the setup wizard stay available, under the warning
**Nudging without the position sensor: watch the roof**. The jog then runs blind:

- the slow duty, after the usual half-second dead time, toward the end you hold, on time alone. It
  can't stop at a magnet: nothing sees one. Watch the roof and let go before an end;
- only while you hold the button: the device stops it half a second after the last keep-alive, so a
  closed page or a lost link stops it too;
- at most the jog's limit (30 s, or less on a short roof); running out the clock is not a fault;
- the [blind close](#blind-close)'s stall stop (`roof.blindSagVolts`), the supply minimum, a late
  control step, the park interlock and **Stop** still stop it;
- the Hall fault stays latched and the position stays unknown (`error` afterwards). The status shows
  `roof.jogging` while it runs (not `roof.blind`).

Only a person can start one: Alpaca, MQTT and the automatic close can't. Every other fault still
refuses the jog (clear it first: with a working Hall sensor the jog is the normal one), and so do
invalid settings, a low or unreadable supply, and, toward open only, the jog's own checks (the
weather safe, no daylight close, the mount parked; see below). The automatic close and the blind close take over from a blind jog, as
from any jog. Each nudge is held by a person, so repeated nudges have no total drive limit.

### Overriding the end magnets

With the Hall sensor working, a magnet that has shifted or a sensor that reads wrong can stop a jog
in the wrong place. Turn on **Don't stop at the end magnets** next to the hold buttons (after **I am
at the roof, watching it**): the warning **The roof won't stop at its ends: watch it** shows, and
the next hold runs blind exactly as above, past any magnet. Afterwards the roof is `unknown`, even
at a magnet: a magnet read at rest doesn't place it again until a move reaches a magnet (a person's
Open or Close, which then stops there at once if it is the target's, or a normal jog) or new roof
settings are saved (for example after teaching the ends again). Imaging apps and MQTT can't move it
meanwhile (the position is unknown). Only a person can override the magnets; any latched fault but
the Hall rail one refuses it.

## A person's jog toward closed

A close always wins (constitution III), so a person's jog toward closed, normal or blind, is never
refused or stopped by the weather (rain included), daylight closing, the mount not confirmed parked
or the automatic close waiting, standing down or unable to move. With the park not confirmed the
page warns **Mount not confirmed parked: watch the telescope**: the person at the roof can see it
and let go; the park interlock doesn't watch this jog. A jog toward open keeps every check and the
interlock. Everything else still applies: attended, hold to run, the slow duty, the jog's limit,
the faults, a move or a waiting close refusing it, and the automatic close taking over when it moves
the roof itself. The close sequence doesn't take the jog for its own close. Imaging apps, MQTT and
Home Assistant can't jog. A wrong motor direction setting makes **Hold to close** open the roof:
let go.

## On the board

The controller runs in its own task on the ESP32, apart from WiFi, the web server and MQTT:

- **Every 20 ms** it reads the Hall sensor (the median of nine readings per step, then of the last five steps), the 12 V supply and,
  with current sense on, the motor current, plus the park switches, on the pins in effect
  ([Pins](pins.md)). It steps
  the motion logic and sets the motor driver at once. A busy network can delay a command; it can
  never prolong a move. The web server runs below it (priority 3 against the task's 5), so a
  burst of requests can't starve a step.
- **With current sense on**, the reading is taken under the 20 kHz PWM, so it is scaled back by
  the duty that was applied. A broken sense wire is caught only if you set `roof.minRunningAmps`
  from a bench measurement (a running current below it after a second is `currentUnreadable`);
  the ADC can't tell the lowest currents from a broken wire, so it is off by default
  ([Calibration](../hardware/calibration.md#current-sense)).
- **A watchdog** on the other processor core looks every 10 ms. If the motor is on and the task
  hasn't stepped for more than 200 ms, it switches the driver off itself and keeps it off until the
  task has latched an `external` fault with the cause `watchdog`. That is ten steps: one step held
  up by the system doesn't stop a move (a move on the ESP32-S3-ETH once faulted at 101 ms, when the
  limit was 100 ms), while a stalled task still has the motor off within about 210 ms, about 7 mm at
  full speed. A step more than 60 ms after the last with the motor on is logged ("Control step 85 ms
  after the last with the motor on"), so a drift towards the limit shows before it stops a move.
  If the task hangs outright, the system watchdog restarts the device, and the EN pull-down holds
  the driver off meanwhile. The watchdog is itself watched: the driver can only switch on while its
  last check is at most 100 ms old (late checks under network load are fine), and if the controller
  wants the motor on when it isn't, it latches `watchdogStopped` rather than wait silently.
  `roof.maxWatchdogBeatAgeMs` shows the worst age seen.
- **Nothing holds up a step.** The control task runs above every other task on its core but the
  system's own (the Ethernet driver's and the network event tasks included), and it never waits on
  the network, the flash while the roof moves, or the serial console: its log lines are written by
  the main loop.
- **A latched fault survives a restart.** It is saved within one step of being latched and latched
  again at start-up before the first step, with the flag that its one blind close has run. A saved record that can't be read back latches a fault
  of its own. Clearing the fault removes it.
- **If the control task or the watchdog can't start**, the motor driver is never switched on until
  a restart, and every command answers that the controller didn't start.
- **A watchdog trip survives a crash.** If the device restarts before the trip's fault was saved
  (a hung task restarted by the system watchdog), the fault is latched again at start-up. A power
  cut at that moment loses it; so does an NVS partition the system has to reformat at start-up.
- **After a start-up** the roof is at the end whose magnet it reads, or `unknown` between the
  magnets. Nothing moves until a command, except that the [automatic close](close-on-unsafe.md) may close an unknown or Hall-failed roof once the weather has been unsafe long enough and the mount is parked. A restart with the roof's position unknown, a fault latched or the Hall sensor failed raises the critical **Roof needs a person** alert at once ([Alerts](alerts.md#roof-needs-a-person)).

### Weather and park checks

Before the motion logic sees a command:

- **Open** is refused unless the [weather verdict](safety-inputs.md) is safe and the mount is
  confirmed parked (as for a close, below: the telescope can be hit either way). An open in progress
  stops (no fault, the estimate kept) as soon as the verdict is no longer safe or the park is lost.
  A person may [confirm an open](close-on-unsafe.md#a-persons-confirmed-open) past daylight and past
  the weather SQMeter alone calls unsafe (not rain, not doubt).
- **Open** is also refused, with the [park switches only](safety-inputs.md#park-switches-only), while
  a park switch hasn't opened in the last 3 roof openings (`parkSwitchCheck`).
- **Close** is refused unless the mount is confirmed parked by the park source: N.I.N.A. reports it
  at park, every fitted park switch reads closed, or both ([Safety inputs](safety-inputs.md#park)). During the close (and an open) this is checked every step; if it no longer
  holds, the motor stops with an `external` fault, cause `parkInterlock`, naming the input that
  failed and the move ("Park lost during the open"). N.I.N.A. merely not answering is not "no longer
  holds" (spec 047): the move goes on to its end on N.I.N.A.'s last answer. The weather never blocks a close.
- An Open or Close refused only for the park **waits for it** when N.I.N.A. can be asked, and moves
  only once the park has held ([Park before every move](close-on-unsafe.md#park-before-every-move)).
  A person may [close once without the park](close-on-unsafe.md#a-persons-confirmed-close).
- **Stop** is always accepted.

If the safety inputs haven't been handed to the controller for 5 s (a stalled main loop), the
weather counts as not safe and the park as not confirmed. While the roof moves, the main loop
tries no MQTT reconnect, and MQTT reads give up after 3 s, so a dead broker can't stall it that
long.

### While the roof moves

Writing the flash pauses the processor's code cache, and with it the control task and the
watchdog; a restart cuts the driver; a change of WiFi network drops the link to N.I.N.A. So the
rest of the device waits for the roof, and some actions also wait for the
[automatic close](close-on-unsafe.md) while it is working: waiting for the park it asked for, or
closing. Backing off after a failed attempt, or stood down (position unknown, a fault, a halted
close, or stopped by a person), it holds nothing, so a broken network or device can still be put
right remotely.
While the home network is down or the setup hotspot is on, a working sequence can't reach N.I.N.A.
anyway, so it holds only uploads, not a restart or a WiFi fix. Stop always stands the automatic
close down, which lifts its hold:

| Action | Roof opening or closing | A close waiting to start | Automatic close working |
|---|---|---|---|
| Settings save, restore without restart | refused | refused | allowed |
| Web UI upload | refused | refused | refused |
| Restart (from the Restart button, after a restore, a firmware upload or joining a network from the hotspot) | refused / waits | refused / waits | refused / waits |
| Restart after a web UI upload (remounts the web UI) | waits | waits | runs |
| Firmware upload (web or command line) | refused | refused | refused |
| Change of WiFi network | refused | refused | refused |
| WiFi scan | refused | refused | refused |

"Refused" is `409` with the reason ("The roof is moving: stop it first, then try again", "A close
is waiting to start: try again once the roof has closed", "The automatic close is under way: try
again once the roof has closed or the weather is safe"). "Waits" is for a restart already
scheduled: it is tried again every 0.2 s and runs once nothing holds it (an ordinary restart also
waits for an upload to finish, and every restart waits for a settings save to finish and for a
latched fault to be saved, so a restart never loses the lock-out). The alerts pause state
and the WiFi network saved after a join are written once the roof is at rest. Command-line OTA is
only serviced while the roof is closed (it can't be stopped part-way) and is refused when it
starts if the roof has moved since.

The check and the move can't race: the roof decides every command under one lock, and every flash
write, upload, restart and MQTT connect checks the roof and registers itself under the same lock.
Whichever comes first, the other sees it.

And before a move starts, **a close always wins**:

- open is refused (`busy`) while anything writes the flash (an upload, command-line OTA, a
  settings save or any other saved value, including the roof's own fault record), the WiFi network
  is being changed or scanned, an MQTT connect is under way or a restart is scheduled;
- a close that would run (the park is confirmed and the motion checks pass, and the roof isn't
  already closed or closing) cancels a scheduled restart and stops an upload at its next chunk; if
  an upload, a flash write, a WiFi change or scan (at most 15 s), or an MQTT connect is still
  finishing, the close waits
  (`roof.closePending`) and starts as soon as it is done, and no MQTT connect or restart starts
  meanwhile. An upload that stops sending counts as finished after 5 s, so a dropped connection
  never blocks a close. The restart after a web UI upload is never cancelled (the filesystem must
  be remounted); it waits until the roof stops;
- once a restart has passed its last check, open and close are refused (`restarting`, "The
  device is restarting") for the moment before the reset; the automatic close treats that as "not
  run" and carries on after the restart;
- stop is never refused, and cancels a waiting close; so does an open that runs, and so does any
  fault (clearing it never starts the old close).

### If WiFi or power is lost mid-move

- **WiFi lost.** The move carries on under the control task, which doesn't depend on WiFi: it ends
  on its magnet or at its timeout. An open stops once the weather can't be confirmed safe (the
  weather source's stale time). N.I.N.A. going quiet doesn't stop either move: one that started with
  the park confirmed goes on to its end, and says so in the log and an information alert (spec 047,
  constitution 12.0.0, II; [A move under way when N.I.N.A. stops answering](close-on-unsafe.md#a-move-under-way-when-nina-stops-answering)).
  A park switch opening still stops it with a `parkInterlock` fault. The device keeps trying the
  saved network; the setup hotspot only opens at start-up.
- **Power lost or a reset** (brown-out, crash, watchdog). The driver's enable line has a pull-down,
  so the motor stops at once and the worm gear holds the roof. After the restart the position is
  unknown unless a magnet is read, nothing moves until a command or the automatic close, and a latched fault is still latched.
  The log names the reason for the reset (power-on, brown-out, software restart, crash, watchdog).
  An automatic close that was running counts as a failed close and is tried again after its
  back-off.

Settings saved at rest are taken at once; saved while stopped part-way, they make the position
unknown.

## Settings

The roof's settings are the `roof` section of the configuration, set on the **Roof** tab of
**Settings** (see the [configuration reference](configuration.md#roof)). The defaults are deliberately cautious and
are meant to be replaced by the values measured on the roof:

- the **travel** and **speed** (time a full move at 100% duty);
- the **Hall thresholds** and which end reads high, from the live reading at each end;
- the **open direction**, if the motor turns the wrong way;
- **current sense**, once the IBT-2's current outputs are wired;
- the **slow duty**: keep it at 40 % or more (the Motion card warns below that). At 25 % the roof
  has crawled at a few millimetres a second with almost no supply sag, which the movement check
  stops;
- **End believed from**, **End magnet expected by**, **Movement sag** and **Movement check time**
  (spec 036): measure the supply sag at the slow duty on the roof and keep **Movement sag** below
  it.
