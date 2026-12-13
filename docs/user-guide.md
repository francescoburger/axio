# User guide

## Connect to Axio

Axio tries saved Wi-Fi networks by priority. A successful connection stays
active even if another saved network becomes available. After about 15 seconds
without a usable STA connection, it enables a WPA2 fallback AP while continuing
to try saved networks.

Join the AP named `Axio-<Tracker ID>` and open `http://192.168.4.1/` manually.
The default password is `12345678`; a previously saved AP password takes
precedence. The full dashboard and outbound OSC are available over the AP.
mDNS is available in STA-only mode. Axio closes the AP when it connects to a
saved Wi-Fi network and obtains an IPv4 address. Reconnect to that Wi-Fi
network and open the dashboard using Axio's LAN IP or hostname.

On the same LAN, open `http://axio.local/`. With several trackers, one device
owns this common entry point; it may be a different tracker from the one you
last visited. Each tracker also keeps its individual
`axio-<12 lowercase hexadecimal MAC digits>.local` hostname. **Network** shows
the hostname, IP and common entry-point state. Peer links open individual
trackers in a new tab.

mDNS depends on local multicast. Guest networks, client isolation, VLANs and
firewall/router settings may prevent resolution or discovery. Try the device's
IP address if `.local` is unavailable. Automatic failover of the common name
can have a visible interruption and is not a guarantee during network partitions.

## Overview

View the tracker identity, status and discovered peers. This page is the single
place to edit the global **Tracker ID**, used by OSC `{id}` placeholders and the
AP name. The individual hardware hostname remains independent of that ID.

**Restart** and, in button mode, **Sleep** require confirmation. Saved settings survive restart;
the in-memory calibration reference starts again at identity quaternion and
zero yaw. Sleep is deep sleep rather than an electrical power switch.
In button mode every reset, including **Restart**, leaves Axio logically off;
release the physical button and hold it again to resume operation. In switch
mode Axio restarts while the switch is LOW and stays off while it is HIGH.
The dashboard hides **Sleep** in switch mode; its API rejects the request with
`switch_controls_power`, so the switch remains the power control.

The battery header displays measured voltage. A missing measurement is shown as
`—`. State of charge, charging status and remaining runtime are not estimated.

## Motion

Motion shows orientation, sensor-frame linear acceleration, relative world-frame
acceleration and gyroscope data. Quaternion values and the isometric orientation
view can be shown together. The view maps yaw to Y, pitch to X and roll to Z;
this display transform does not change transmitted data or core calculations.

Telemetry is requested while Motion is visible and Live. **Pause**, leaving the
page or hiding the browser page stops those requests. The client targets 10 Hz
and backs off to 5 Hz after errors; this display rate is separate from IMU
acquisition and OSC transmission.

Place the tracker in the desired reference pose before selecting **Calibration**
or briefly pressing and releasing the physical button, if fitted. This replaces the
quaternion and yaw references in RAM. It is reference calibration, distinct
from the BNO055's internal sensor calibration. It is not saved across restart,
and no automatic reference calibration occurs at boot.

Values retain V1.1 scaling and are not clamped to ±1. “World” acceleration is
relative to the chosen reference pose. See the [field catalog](protocols.md#osc-field-catalog)
and [baseline mathematics](baseline-v1.1.md) for the exact conventions.

## OSC

Add the receiving computer's numeric IPv4 address and UDP port under
**Destinations**. Use the computer's AP-side address during fallback and its
LAN address after Axio joins a saved Wi-Fi network. Update the destination if
the address changes and keep the receiver listening on the configured UDP
port. The OSC stream can pause during the change.
The current implementation permits up to eight destinations; this is a
provisional resource bound, not a benchmarked capacity guarantee.

Set **Main Address**, choose fields in the five groups and enter group suffixes.
The preview shows expanded addresses and argument order. `{id}` expands to the
global Tracker ID. Groups sharing an address are merged in group order. An empty
suffix uses Main Address directly; deselected groups produce no message.

**Send Interval** is an integer from 10 to 65,535 ms. One due message is sent
as a plain OSC message; several due messages are bundled together. Scheduling
uses fresh complete samples, so the interval is a request rather than a promise
of exact packet timing. Every data argument is OSC float32.

**Validate** checks the draft without saving it. **Apply** validates, persists
and activates it. Changes remain drafts until applied; navigation warns about
unsaved edits. Keep the receiver on the same reachable network and allow its
UDP port through the host firewall where needed.

Under **Advanced**, set the listener port, calibration address and optional
calibration acknowledgement address/destination. The default listener is 16889
and the default command address is `/calibration`. Existing saved `/tare`
addresses remain supported. Incoming OSC calibration commands require STA-only
mode. See [calibration over OSC](protocols.md#osc-calibration).

The existing **Configuration Files** controls handle OSC editor JSON: Import
loads a validated draft and still requires Apply; Export downloads the draft.
They do not back up Wi-Fi credentials or the whole device. The imported Tracker
ID is replaced with the current global ID.

## Network

Each saved network has its own **Autoconnect** button beside its name and
order controls. Click it to toggle the setting, then select **Apply**. The setting is saved
with that network's credentials and priority. If you turn off auto-connect
for the connected network, Axio disconnects and tries the other enabled
networks in priority order. If you turn it off for every saved network, join
Axio's protected access point and open `http://192.168.4.1/` to enable one
again.

Save up to eight networks and order them from highest to lowest priority. Saved
passwords are not prefilled. Leaving a saved password untouched preserves it;
explicitly clearing a STA password selects an open network. Renaming or
reordering an existing row preserves its secret through its original record
reference. A new network needs its credentials entered explicitly.

The AP password field starts empty to mean unchanged. Enter a replacement if
needed; the AP remains protected with WPA2. Use **Validate** before **Apply**.
Applying saves the configuration before changing radio settings and may
disconnect the browser. Reconnect by individual hostname/IP or fallback AP.
If the response is lost, inspect the device's current state before repeating
the change: it may already have been committed.

There is no captive DNS redirect, Internet sharing or automatic OSC routing
based on discovered peers. The dashboard has no LAN user authentication;
its per-boot token and Host/Origin checks protect browser requests and do not
constitute account-based access control.

## Diagnostics

Refresh system, sensor, OSC and network metrics on demand. **Detailed Metrics**
exposes additional counters. **Reset Metrics** requires confirmation and clears
resettable counters while keeping saved settings and the calibration reference.
Boot-lifetime values such as minimum heap have a different scope.
**Sensor Restarts (This Session)** counts acknowledged software resets of
the BNO055 that passed the sensor boot check. The count survives a software
restart of the tracker and resets on the next power session. Reset Metrics
leaves this count and the recovery event log available.

An IMU state of `init_failed` means sensor initialization failed; a board
without a BNO055 can still serve the dashboard and participate in discovery.
On a read error, the last valid sample remains available with an explicit error
state. The dashboard keeps the last valid timestamp and sequence. A confirmed
fault temporarily pauses OSC while Axio restarts I²C and attempts to recover
the sensor. OSC resumes when recovery is verified and a complete new sample
arrives. The switch build can restart the tracker once per power session when
local recovery fails.

The USB recovery log holds the latest 64 events in RTC memory. It can survive
software restart and deep sleep while that memory has power. Export the log
with the read-only collector:

```sh
.venv/bin/python -B tools/axio_debug_log.py --port /dev/cu.usbmodemXXXX --output captures/axio-recovery.json
```

## Physical button and sleep

Presence and power mode are build options in
[`hardware_config.h`](../firmware/Axio/hardware_config.h); see the
[assembly configuration table](getting-started.md#physical-controls-configuration).
At least one physical control is required to compile. The current defaults
replace the D3 button with the maintained switch (GPIO5 C3 / GPIO4 S3), with
no physical button fitted. Switch wiring is still untested on hardware.

In **button power mode**:

- Brief press and release while running: calibrate the reference.
- Hold for 5 seconds: suspend the sensor and stop communications. The LED then
  flashes three times. Deep sleep starts after both the LED sequence completes
  and the button has been released stably for 100 ms.
- Hold for about 3 seconds to wake. The internal acceptance threshold is 1.6 s;
  perceived wake time includes boot. A button held during startup must be
  released before normal button actions are armed.
- Connecting or disconnecting USB, restoring power after battery discharge,
  and any reset leave Axio logically off. After power is available, release
  the button and make a fresh long press. A button already held during power
  restoration must first be released for 100 ms before deep sleep is armed.

Normal startup requires both a deep-sleep reset and the board's button wake
cause, followed by the existing long-press check. Other boots return to sleep
before IMU, application USB diagnostics, Wi-Fi, OSC or HTTP initialization.
No power-state flag is written to flash. See
[button-only boot validation and hardware limits](button-boot-validation.md).

Wake uses the active-LOW button with a pull-up: GPIO5 on C3, GPIO4 with RTC
EXT0 on S3. A long sleep press does not also calibrate
on release. The sensor's SUSPEND setting is read back before sleep; preparation
errors prevent normal completion and trigger a recovery attempt. Deep-sleep
current and exact physical timing have not been independently measured.

In **switch power mode**, the maintained active-LOW switch controls power:

- LOW starts Axio, including from cold power-up, reset and deep sleep; no
  long-press qualification or stable-release delay is applied.
- HIGH requests shutdown on the next serviced loop. The sensor's normal
  CONFIG/SUSPEND sequence and communication shutdown still take time; there
  is no button release wait or shutdown LED animation.
- A return to LOW during shutdown causes immediate level-triggered wake after
  sleep entry and a normal boot. The sensor reference starts at identity/zero.
- Shutdown also proceeds if the IMU is missing or its suspend operations fail;
  sensor suspension cannot be guaranteed in that case. Communication shutdown
  is attempted for up to 3 seconds before sleep proceeds. If wake configuration
  fails at final sleep entry, the controller remains in `failed` without sleep;
  recovery requires an external reset after the fault is corrected.
- A fitted button retains short-press calibration. Long presses do not sleep
  or calibrate on release. An absent button is never read or configured.

In button mode a fitted switch has no effect on power. With no button fitted,
only remote reference calibration is available. No switch debounce delay is
added; contact bounce can cause extra sleep/wake cycles. Firmware off is deep
sleep, not electrical isolation. Startup and response latency depend on boot,
loop service and the hardware; these changes have not been tested on a device.

## LED feedback

| Event | Signal |
| --- | --- |
| Startup or accepted wake | One 500 ms pulse after firmware setup completes |
| Successful reference calibration | Two 100 ms pulses, separated by 100 ms off |
| Entering deep sleep in button mode | Three 100 ms pulses, separated by 100 ms off, after the sensor and communications stop |

Switch shutdown forces the LED off without waiting for this pattern.

Each signal ends with a 100 ms dark interval. The LED is off during normal
operation and is held at its inactive level for deep sleep. Startup feedback
indicates that firmware setup has finished; it is not a sensor-health check.
A rejected short wake press keeps the LED off and returns to sleep.

Calibration feedback is shared by the physical button, dashboard, USB and OSC,
including supported legacy aliases. Failed calibration does not generate a
confirmation. A calibration arriving during startup waits until the startup
signal finishes. Repeated requests during a signal coalesce into one pending
confirmation. Shutdown takes priority and clears pending confirmations;
sleep-preparation recovery cancels the shutdown signal.

The patterns use the normal loop without blocking delays. Delayed loop service
can extend a pulse; missed transitions are not replayed in a burst. C3 uses an
external LED on GPIO3 / D1, active HIGH; S3 uses its onboard GPIO21 user LED,
active LOW. Both pin and polarity are set in
[`hardware_config.h`](../firmware/Axio/hardware_config.h). See
[Getting started](getting-started.md#hardware) for wiring.

## Known operating limits

The HTTP server handles one connection at a time. Concurrent clients can cause
timeouts: this was reproduced with a probe plus a browser and accepted for the
current milestone. Two distinct browser clients were not separately tested.
Longer endurance, battery accuracy and network partition coverage also have
limits. Consult [validation and known limits](validation.md) before relying on
a particular performance or availability target.
