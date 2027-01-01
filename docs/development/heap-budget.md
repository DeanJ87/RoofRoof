# Heap budget

The ESP32 has two heaps that matter here. `heap8Bit` in `/api/status` is the one `malloc` and `new`
use (byte-addressable RAM); `freeHeap` and `maxAllocHeap` also count about 59 KB of IRAM that
ordinary allocations never get. A request, a WebSocket frame or a TLS session needs a single free
block, so the **largest free block** is the number that decides whether the device can answer.

Spec 038 measured where that heap goes and cut what was never used. This page is the budget: keep
it current when a change adds a task, a kept buffer or static data.

## Measuring

- `GET /api/diag/heap` (REST reference): totals, regions, blocks by size, the 16 largest blocks in
  use with task stacks named, and every task's stack with the least it has had left.
- `/api/status` `heapStages`: free memory after each start-up stage (`free` counts IRAM too;
  `largest` is the 8-bit heap).
- `tools/soak/ws_soak.py`: at rest and under load, with floors (below).
- `tools/firmware/heap_budget.py`: what the firmware keeps for good, from the sources and the
  `.elf` (CI, after the build).
- Spec 045: `/api/status` `heap8Bit.largestLow15m` / `largestLow60m`, and in the census the last
  hour minute by minute (`Trend`) and the free blocks of 1 KB or more with what is in use between
  them (`Free blocks ...`): what cut the largest block apart.

## The budget

Kept for the device's lifetime (bytes):

| Consumer | Before 038 | After 038 | Notes |
|---|---:|---:|---|
| Static data (`.dram0.data` + `.dram0.bss`) | 61,212 | 61,228 | the roof's state, timer interrupt stack, WiFi |
| loop task stack | 12,288 | 10,240 | measured peak about 7.3 KB |
| `async_tcp` task stack | 11,264 | 8,192 | measured peak about 5 KB |
| `esp_timer` task stack | 8,192 | 4,096 | motor watchdog, restart timer, WiFi timers |
| `safetyPoll` task stack | 8,192 | 8,192 | room for an https SQMeter's TLS handshake |
| roof task stack | 6,144 | 6,144 | measured peak about 3.3 KB |
| Frame pool (spec 037) | 10,240 | 10,240 | 2 x 5 KB live-update frames |
| MQTT buffer | 3,072 | 3,072 | the largest MQTT document |
| Emergency reserve | 0 | 2,048 | given up instead of `abort()` |
| MQTT read buffer (spec 045) | grown to up to 4,096 at run time | 4,096 at start | `DualStackClient::rx`, taken whole when MQTT starts |
| Recent alerts (spec 045) | 4,620 on the heap + 2 strings per alert | 8,200 static | 20 fixed records: title 64, message 192, detail 32 per channel |
| WiFi static RX buffers | 6,400 | 6,400 | 4 x 1.6 KB, set by the Arduino core at run time |
| **Sum of the above** | **127,004** | **119,852** | **-7.2 KB** |

On demand (taken while in use, then freed):

| Consumer | Before 038 | After 038 | Notes |
|---|---:|---:|---|
| `alerts` task stack | 8,192 | 8,192 | started for an HTTPS alert, exits when idle; spec 053: on core 0, deepest static path 5.8 KB |
| `config_save` task stack (fix 041) | - | 10,240 | every web settings save, while it runs (was on `async_tcp`) |
| `backup_job` task stack | 8,192 | 10,240 (fix 041) | a backup or a restore preview |
| TLS session (alert, https SQMeter) | about 25-40 KB | same | dynamic buffers, 16 KB in / 4 KB out at most; spec 053: an alert's only starts above the TLS floor |
| Unsent data per connection | up to 5,744 | up to 5,744 | `CONFIG_LWIP_TCP_SND_BUF_DEFAULT`; halving it stalled MQTT after a network return |
| Status reply | 3 KB pool + 1 KB pieces | same | at most 2 replies in flight (spec 037) |
| `GET /api/config` | 2 x 9.7 KB | same | behind the memory guard |
| WiFi dynamic RX/TX buffers | up to 32 each | same | 1.6 KB each, while traffic is in flight |

On the board:

| Reading | Before 038 (main) | After 038 |
|---|---:|---:|
| Fresh boot (uptime 7 s), `heap8Bit` free / largest | 64.8 KB / 38.9 KB | 62.6 KB / 34.8 KB |
| At rest after 3-4 min, 3 pages open: free / largest | 45-56 KB / 13-37 KB | 67.6-69.3 KB / 57.3-61.4 KB |
| `heapStages` "setup complete" largest | 69,620 B | 77,812 B |
| Least stack left: loop / `async_tcp` / `esp_timer` | 4,996 / 6,264 / - B | 2,940 / 3,492 / 3,768 B |
| Network drop and return at rest, 3 pages: lowest free since start | 352 B | 1,768 B (no restart, reserve not needed, 20 replies busy) |
| Spec 037 soak, 10 min: largest block lowest | 10.2 KB | bench (pending) |
| Spec 037 soak: free heap lowest | 21.1 KB | bench (pending) |

## Floors

| Check | Floor | Where |
|---|---|---|
| Kept for good (stacks, buffers, static data) | `tools/firmware/heap-budget.json` | CI, after the firmware build |
| A settings save's deepest path, with 1 KB to spare, within its task's stack; never on `async_tcp` | `tools/firmware/stack_depth.py` | CI, after the firmware build |
| Largest block at rest | 40 KB | `ws_soak.py --clients 0 --also --minutes 3 --floor 40960` |
| Spec 037 soak, 10 minutes | largest 20 KB, free 15 KB | `ws_soak.py --clients 4 --floor 20480 --free-floor 15360 --also ...` |

To record growth on purpose: `python3 tools/firmware/heap_budget.py --update-baseline --reason "..."`
after a build, and update the tables here.

## Over a session (spec 045)

The free heap can stay the same while the largest block falls: something made at run time and
kept lands inside the largest free block and cuts it. On main e3a09a4 the region holding the
largest block went from 63 KB largest to 38.7 KB within 15 minutes of a page being open on the
dashboard and stayed there with the page closed (free unchanged, about 50 more blocks in use than
at start). The rules since spec 045:

- **Nothing kept is made at run time when it can be kept from the start**: live frames are written
  in place in the frame pool, the recent alerts are static records, the MQTT read buffer is taken
  whole when MQTT starts, the WebSocket bookkeeping is copied onto the stack.
- **A page costs one file once**: the hashed `/assets/` files are cached by the browser for a year
  (a new UI has new names); a reload fetches `index.html` only. Without the cache a page load was
  six streams of about 10 KB each at once.
- **A page asks once**: the banners read the live status the page already receives, not
  `GET /api/status` every 5-10 s.
- **A memory rule asks for what the work needs**, measured (`measureJson`), not a fixed size: the
  heap reports its largest block at class boundaries (20,468 B for a 20 KB block), so "at least 20
  KB" refused every settings save.

On the bench, beside the harness's load for an hour:

```bash
python3 tools/soak/ws_soak.py --host 192.168.1.245 --clients 2 --minutes 60 --page-load 30 \
    --also /api/status@1 "/api/v1/dome/0/shutterstatus?ClientID=1&ClientTransactionID=1@1" \
    --floor 16384 --max-drift 12288
```

`largestDrift` is how far the best largest block of the last 5 samples fell below that of the
first 5; a pass keeps it within 12 KB. Read `GET /api/diag/heap` at the end: its free-block map
names what sits between the large free blocks.

There is no automatic restart for fragmentation (spec 045 research R6): what is still made at run
time is bounded (16 TCP connections and 3 pages per endpoint on the classic ESP32, 32 and 8 on the ESP32-S3-ETH, the queues' fixed room) and freed when its connection
ends.

The ESP32-S3-ETH's larger numbers (`ConnectionBudget::S3_ETH`) cost little internal RAM: every
client of an endpoint is sent the same pooled frame (the two 5 KB buffers, in PSRAM there as
blocks over 4 KB go to PSRAM), each client queues at most one frame (`WS_MAX_QUEUED_MESSAGES=1`),
and lwIP's connection blocks and send buffers prefer PSRAM (`CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`).
What stays internal is each client's own objects, about 1.5-2 KB (the WebSocket and TCP client and
their two queues), so ten more pages take about 20 KB of the 115 KB or more the S3 keeps free.
Measure it with `tools/soak/ws_soak.py` and 8 pages per endpoint after a change.

## When the heap runs out anyway

Checked allocations (`new (std::nothrow)`, `malloc`, the reply pieces) fail softly: the request is
answered `503` busy. The throwing `operator new` (strings, lists and callbacks inside libraries)
can't fail softly without exceptions, so the firmware keeps a 2 KB reserve: the C++ new-handler
frees it and the allocation is retried. While it is spent the memory guard answers non-essential
requests busy; the main loop takes it back once the largest block is 8 KB again and logs the use.
`heap8Bit.reserveSpent` counts the uses since start.

## After a network outage

Everything that lost its connection used to reconnect in the same seconds: the clients polling the
device, MQTT and all its Home Assistant discovery documents, the queued alerts, the safety polls,
the clock. On main before spec 038 that took the heap's lowest point to 352 B; with spec 038's
stagger (MQTT 3 s, alerts 8 s) the board still lost 50-55 KB of its 60 KB free within 10 s of a
return (finding F51, spec 048 research R1).

Spec 048 gives the minute after a return its own schedule (`ConnectionBudget::NetworkReturn`). A
return is the link coming back, or, when an access point keeps its clients while its uplink is down,
a client connecting after 30 s with none.

| What | In the first 30 s | 30-60 s | After |
|---|---|---|---|
| Inbound connections open at once (`InboundGate`, at accept) | 3, past the first only with 16 KB in one block | 4, the same rule | 8 |
| Built replies sent at once (the memory guard) | 1 | 2 | 2 |
| MQTT connect (`MqttRetry`) | from 10 s, with 16 KB in one block | 5 s apart, doubled after a failure up to 30 s | 6 KB in one block |
| Discovery configs (`HaDiscovery::Pacer`) | one per 200 ms with 16 KB in one block, skipped when the broker kept this boot's set | the same | 6 KB in one block |
| Queued alerts | from 15 s, one per 5 s | one per 5 s | one a second |
| Safety polls | at once, unchanged | | |

A connection over the limit is answered a fixed `503` (`Retry-After: 2`) as it is accepted: no
request object is made for it. `GET /api/diag/heap` marks the trend's minutes with a return and lists
the last 8 returns with the heap's lows over the minute after each, sampled ten times a second.

On the bench, cutting the roof's network five times while it is polled (the `--cut` and
`--restore` commands are whatever takes your network away):

```bash
python3 tools/soak/return_soak.py --host 192.168.1.245 --cycles 5 --down 90 --up 120 \
    --cut "..." --restore "..." \
    --also /api/status@1 "/api/v1/dome/0/shutterstatus?ClientID=1&ClientTransactionID=1@1"
```

A pass: no restart, the reserve never spent, a return recorded for every cut, and the largest
block at or above 16 KB after each.

## Alerts and the roof (spec 053)

Findings F55/F56: with Pushover on, an alert's TLS session started with the largest block near
5 KB; the roof's control steps came 344 ms late and the device restarted on its interrupt watchdog
(crash records 44 and 45). An HTTPS alert now:

- is handed over by the main loop through a fixed queue of 8 jobs (`Alerts::SendQueue`, a few steps
  under a spinlock, nothing allocated but the job itself); full, the oldest non-critical job is
  failed ("Queue full") and the outbox sends it again; the roof's control task never touches it;
- is sent by the `alerts` task: priority 1 on core 0, while the roof's control task is priority 5
  on core 1, so a handshake's arithmetic never shares the control task's core;
- starts its TLS session only with the roof still and the 8-bit heap at or above the **TLS floor**
  (`HeapSafe::tlsFits`): a 44 KiB (45,056 B) free block, so the session comes out of one region and
  leaves the scattered small blocks to the web server and the network, and 56 KiB (57,344 B) free,
  so about 16 KB is left with the session at its largest (the spec 037 soak's floor). The floor is
  checked again after the HTTPS lock is taken (an https SQMeter's session may have come first).
  Below it the send waits 2 s, doubling to 30 s; after 10 minutes it is skipped for now.

| Reading (board, before spec 053) | Largest block | Free | TLS floor |
|---|---:|---:|---|
| At rest, spec 038 | 57.3-61.4 KB | 67.6-69.3 KB | goes |
| At rest, finding F51 (spec 045 build) | 38.9 KB | 63.7 KB | waits |
| Main 6275f8a, live board, 2026-11-27 | 47.1 KB (lowest 23.5 KB in 15 min) | 59.5 KB | goes, waits in the dips |
| F55, when the alerts went out | 5.4 KB | - | waits |

The `alerts` stack stays 8 KB: `tools/firmware/stack_depth.py` (CI) follows an HTTPS alert from
the task down through `HTTPClient` and the secure client's connect into the mbedTLS handshake:
deepest 5,792 B, with the 1 KB margin 6,816 B of 8,192 B. mbedTLS calls through pointers (the
random generator, the cipher and digest tables) that the check can't follow, so the measured
least-left matters: the task logs it when it stops ("Alert task idle: stopped (least stack left
N B of 8192 B)") and `GET /api/diag/heap` keeps the least since start.

On the bench (owner check, spec 053): with Pushover on, each send logs "pushover HTTP 200 in N ms:
heap free A B (largest B B) before, C B with the session open"; A - C is about what the session
held. The floor wants about 40 KB for the session plus 16 KB left; if the bench shows sessions well
under 40 KB, lower `TLS_MIN_FREE_BYTES` with the measurement in its comment.

## Stack depth of a settings save (fix 041)

Spec 038 sized `async_tcp` from the peaks the crash snapshots had recorded; a settings save wasn't
among them, and on the board it overflowed the 8 KB stack (stack left 0-8 B, in the analog check's
`snprintf` of a float, under `Config::applyJson`'s 3 KB frame). Saves now run on their own task
(`include/SaveTask.h`), and `tools/firmware/stack_depth.py` reads the build: each function's frame
from its `entry` instruction, its direct calls, and the deepest path from the save's stages. On the
fix's build: deepest 6,288 B of the save task's 10,240 B, and 7,216 B of the backup task's 10,240 B.
It is an upper bound (it takes the worst branch everywhere, a malloc's own path included).

On the bench, after a save: the log line "Config save: stack low-water N B on the save task, M B on
async_tcp" gives what was left on both; N should stay above 2 KB.

