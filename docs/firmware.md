# Axio firmware reference

## Build and source layout

The [sketch](../firmware/Axio/Axio.ino) delegates setup and the loop to
[`AxioRuntime.cpp`](../firmware/Axio/src/AxioRuntime.cpp). Arduino builds the
sketch and its `src/` tree together. GPIO numbers, the BNO055 I²C
address `0x29` and LED polarity live in
[`hardware_config.h`](../firmware/Axio/hardware_config.h).

The [toolchain lock](../toolchain.lock.json) records the Arduino core and
library versions. The [board profiles](../scripts/board_config.sh) record
partition, flash and USB options for both targets. Firmware requires USB CDC
on boot. `setupAxio()` sets the running CPU to 160 MHz on both targets, even
when the S3 build profile selects 240 MHz.

Firmware build artifacts and local test output go under `.build/`. The
following commands build or test without uploading.

```sh
bash scripts/compile.sh --board c3
bash scripts/compile.sh --board s3
python3 -B -m unittest discover -s tests -v
```

Set `BNO055_LIBRARY` to the locked Adafruit BNO055 library directory if it is
outside the default Arduino library location on macOS.

The build regenerates [`WebAssets.h`](../firmware/Axio/src/web/WebAssets.h) from
[`firmware/Axio/web/`](../firmware/Axio/web) with
[`package_web.py`](../scripts/package_web.py). The checked-in gzip assets let
Arduino IDE compile directly. Regenerate them after editing the web sources.

## Acquisition, calibration and recovery

[`Scheduler.h`](../firmware/Axio/src/core/Scheduler.h) schedules acquisition
every 10 ms using unsigned `millis()` subtraction, with no catch-up.
[`ImuManager.h`](../firmware/Axio/src/core/ImuManager.h) reads quaternion, Euler
angles, linear acceleration and gyro sequentially. A successful read publishes
one complete sample with a new sequence and a monotonic 64-bit completion
timestamp. On failure it preserves the previous sample and reports the error.
Those reads span several I²C transactions. Transports use the published sample
and perform no acquisition. Startup and sensor recovery use the axis map and
signs selected by `BNO055_PLACEMENT` (0–7 for P0–P7, Axio default P0).
Startup enables the external crystal. Startup initialization failure leaves
`InitFailed`.

All reference-calibration paths go through `ImuManager::calibrateReference()`.
Both reference reads must succeed before either value changes. The quaternion
starts at identity and yaw at zero. Calibration updates RAM only, and the
success callback triggers LED feedback. The HandTracker V1.1 order and
precision are part of the contract in
[`Calibration.h`](../firmware/Axio/src/core/Calibration.h).

- Save `referenceQuaternion.conjugate()` and yaw truncated to `int`. Multiply
  the saved conjugate by the current quaternion in that order. Emit `w, x, y, z`.
- Use `((((int)euler.x() - yawOffset + 360 + 180) % 360) / 360.0) * 2 - 1`
  for yaw, `-1 * (int)euler.z() / 180.0` for roll, and
  `(int)euler.y() / 90.0` for pitch. Preserve truncation toward zero and C++
  signed remainder semantics.
- Narrow quaternion components and sensor-frame acceleration to float before
  computing world acceleration with the existing matrix and operation order.
  Divide both acceleration vectors by `35.0` after the rotation. Truncate each
  gyro component in degrees per second before dividing by `1500.0`.
- Preserve the original precision and values without normalization or clamping.
  The browser may normalize its display quaternion independently.

[`test_calibration_regression.py`](../tests/test_calibration_regression.py)
compares production calibration with 1,345 fixed inputs and exact Axio outputs
in [`calibration-vectors.txt`](../tests/fixtures/calibration-vectors.txt).
Each row contains one input and its expected output, separated by ` | `.
The host test also checks an independent Python implementation and verifies
the frozen [Phase 0 fixture](../tests/fixtures/phase0-Axio.ino) by SHA-256.

The immutable V1.1 sketch lives at `6f6e6c0:reference/HandTrackerV1_1.ino` in
Git history. Its SHA-256 is
`40c8113e8cb8d0ef0229ffc50282933e889a94c3e8795f8dac942a1968aaf259`.

[`BnoRecovery.h`](../firmware/Axio/src/core/BnoRecovery.h) confirms a runtime
fault after three consecutive bad samples following a valid sample. An
all-zero quaternion is a bad sample even when the bus reads succeed. Recovery
mutes OSC, restarts I²C, restores and verifies the sensor configuration and
checks for complete samples. Preserve the 650 ms quiet window after a sensor
reset write, including a write with no ACK. Recovery verifies the internal
clock before testing the external crystal and can fall back to internal clock.
The production build resumes OSC after verified recovery and a complete sample.
If local recovery is exhausted, switch mode can restart the ESP32 once per
power session and then requires three consecutive valid samples before resuming
OSC. `DEBUG STATUS` and `DEBUG EVENTS` expose the RTC recovery log. Match event
uptime with `boot_id` across warm restarts. A cold boot starts a fresh log.

## OSC, networking and persistence

[`OscRuntime.cpp`](../firmware/Axio/src/transport/OscRuntime.cpp) connects UDP
and NVS to the [OSC engine](../firmware/Axio/src/osc/Engine.h). The engine
consumes each fresh sample at most once and skips missed deadlines. Schema 1 at
100 Hz follows fresh sequences directly. Adding a deadline check to that path
can drop samples due to completion jitter. Schema 2 uses interval deadlines.
Measure acquisition, scheduled sends, local UDP acceptance and decoded receiver
packets separately.

The [OSC configuration](../firmware/Axio/src/osc/Config.h) accepts legacy schema
1 and the dashboard's schema 2. Schema 2 uses one interval, merges selected
fields with the same expanded address in group order and routes to every
destination. One due message is plain OSC. Multiple due messages use an
immediate bundle. Data arguments are float32. The implementation budgets eight
destinations, 16 messages, 16 arguments per message and 1,400 bytes per datagram.
These are implementation bounds, and the combined datagram still has to fit.

The calibration endpoint defaults to `/calibration` on UDP port `16889`.
The same listener handles commands in AP and STA modes. It accepts a plain
message with no arguments, one int32 or one finite float32. Any accepted argument
triggers calibration using the current sensor pose. After successful calibration,
an enabled acknowledgement sends `,i` with value `1` to its configured OSC
destination. Preserve saved `/tare` endpoints and the default aliases where they
do not conflict. See the [packet codec](../firmware/Axio/src/osc/Codec.h).

OSC and Wi-Fi have separate two-slot NVS journals. Verify the inactive slot
before committing its generation and switching active settings. Do not recover
an uncommitted newer slot. With an active AP or STA address, OSC opens a new
listen port before saving it, then switches sockets after the commit. If opening
the port or saving the configuration fails, the existing listener stays active.
Wi-Fi can migrate valid SDK settings without erasing the SDK copy. An intentionally
saved empty list stays empty. AXW1/AXW2 default all saved networks to Autoconnect.
AXW3's global flag becomes each network's initial value. AXW4 stores Autoconnect
per network. See the
[OSC transaction](../firmware/Axio/src/osc/Transaction.h) and
[Wi-Fi journal](../firmware/Axio/src/connectivity/ConnectivityManager.h).

STA tries enabled networks in priority order, using insertion order for ties.
An attempt has a 10 s budget and backoff can reach 30 s. STA modem sleep is
currently disabled. The WPA2 fallback AP is requested after 15 s offline,
or without the normal delay when saved networks are all disabled. One active
UDP socket handles commands, motion output and acknowledgements. Its local port
is the configured OSC listen port. It binds to the AP IPv4 address in fallback
and the STA IPv4 address on the LAN. If STA obtains an IPv4 address while the AP
is still up, OSC pauses until the AP stops and then rebinds to the STA address.
Keep the AP's dashboard reachable between retries if the radio fails to shut
down the AP.

Check `METRICS` → `engine.listening` for the active socket. For a missing
calibration command in fallback, check the tracker's AP address and configured
listen port. For missing motion or acknowledgement packets, check the receiver's
AP-side address and destination port. If ICMP `Port Unreachable` appears, match
its quoted UDP endpoint to the actual OSC route before attributing the failure
to Axio. The [OSC runtime harness](../tests/osc_runtime_harness.cpp) exercises
AP and STA command reception, acknowledgement, socket rebinding and failed port
changes. The [OSC hardware probe](../tools/osc_hardware_test.py) takes the
tracker's active IP in `--tracker-ip`.

[`DiscoveryRuntime.cpp`](../firmware/Axio/src/connectivity/DiscoveryRuntime.cpp)
uses native mDNS in STA-only mode. `_axio._udp` advertises tracker metadata and
`_http._tcp` advertises the dashboard. The `axio.local` leader uses the native
hostname `axio` and delegates its individual MAC-based hostname. Standbys use
their individual hostname as the native one. A delegated common alias can
advertise multiple A records, so keep common-name ownership in the native
responder. Leader announcements every five seconds support reconciliation
after a partition. Inspect election role, native hostname, received DNS records and
actual HTTP reachability separately. Peer cache entries never add OSC routes.

## Dashboard and USB diagnostics

[`DashboardHttp.h`](../firmware/Axio/src/web/DashboardHttp.h) serves one client
at a time on the active STA or AP address. Its absolute request timeout is 5 s,
with per-tick budgets of 256 B RX and 512 B TX, a 1,024 B header limit and a
3,072 B body limit. Concurrent browser and probe traffic has caused timeouts.
When diagnosing latency, record TCP connection, headers and body separately.
Server loop ticks alone show service opportunities, while client measurements
show delivery. Compare with IMU timing before changing HTTP budgets.

[`DashboardService.h`](../firmware/Axio/src/web/DashboardService.h) defines the
route and command contracts. Read `/api/snapshot` for state, `/api/sample` for
motion and `/api/power` for transitions. POST checks the Host, any supplied
Origin and the per-boot `X-Axio-Token` from `/api/session`. These checks provide
no user authentication. Network mutations use a revision and original row
references to reject stale edits and preserve unchanged secrets. An omitted
`auto_connect` keeps the original value or defaults to enabled for a new row.
Network and identity changes can activate after a client disconnects. Restart
and sleep require a delivered acknowledgement before starting the transition.
The sample response refreshes at most at 10 Hz. Battery values average 16
successful ADC reads with the existing divider formula. A zero ADC result is
skipped as a failed read. The firmware does not estimate state of charge.

[`SerialProtocol.h`](../firmware/Axio/src/diagnostics/SerialProtocol.h) handles
one ASCII request per line, as in `AXIO 1 STATUS`, with a correlated JSON
reply. Use unique request IDs across sessions so a delayed reply cannot be
mistaken for the current one. The RX buffer is sized to `MaxLine + 1` before
USB starts. The default CDC buffer dropped bytes from configuration requests.
Useful read-only commands include `INFO`, `STATUS`, `METRICS`, `CONFIG GET`,
`WIFI GET`, `DISCOVERY GET`, `DEBUG STATUS` and `DEBUG EVENTS [cursor]`. Page
through debug events using the returned `next_after` while `more` is true.
Diagnostic counter windows and boot-lifetime connectivity counters have
different scopes. Keep credentials and captures out of Git.

## Power and wake regressions

[`WakeRuntime.cpp`](../firmware/Axio/src/power/WakeRuntime.cpp) selects C3 GPIO
LOW wake or S3 RTC EXT0 LOW wake. Button mode requires a genuine deep-sleep
button wake and a 1.6 s qualified hold. Other resets leave the device off.
While running, a five-second press starts sensor suspension and shuts down
communications. The controller waits for LED feedback and 100 ms of stable
release before sleep. HIGH wake previously failed with an active-LOW button
wired to ground because the C3 sleep configuration can select a pull-down.
Preserve LOW wake and verify physical wake separately from host state tests.

Switch mode follows the input at startup and on reset. It starts with LOW and
requests shutdown with HIGH. Shutdown can proceed after a sensor or service
stop failure, but a wake-configuration failure prevents entry into sleep.
Switch shutdown skips the button release and LED pattern waits. A return to
LOW during shutdown can wake the board once it enters sleep. No power state
is persisted. Keep button and switch handling independent when both are fitted.
See the [power controller](../firmware/Axio/src/power/PowerController.h).

Host tests cover state and protocol behavior. Electrical wake timing, sleep
current, ADC accuracy, physical NVS power cuts and packet delivery need
separate device measurements. Capture the firmware revision, board, interface
and time window when comparing hardware behavior.
