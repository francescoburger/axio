# AxioDebug

AxioDebug records the BNO055 zero-output incident using the saved Axio
network and OSC settings. It rejects all-zero quaternions. Three consecutive
bad reads after a valid sample confirm a fault. AxioDebug closes its OSC
sockets during recovery. The default rehearsal build keeps OSC muted until
the next power cycle. The OSC resume build reopens OSC on the first complete
sample after local recovery has been verified, including a verified return to
the internal clock. After an automatic ESP32 restart, it waits for three
consecutive complete samples. Both builds retain the USB and RTC log and
allow one automatic ESP32 restart per power session.

## Recovery during a rehearsal

1. Restart the I²C driver with the existing pins and frequency. Identify the
   BNO055, then enter and verify CONFIGMODE and wait for idle. Send a software
   reset and wait at least 650 ms before accessing I²C. A reset write without
   an ACK still triggers the full quiet period before another attempt.
2. Restore normal power, the Axio axis mapping and signs, and the reset-default
   units. Leave the oscillator selection alone when the sensor already
   reports the internal clock. After a change to the internal clock, poll
   clock status and verify the source before proceeding. Verify the register
   values, NDOF, and sensor fusion. The acquisition path must then produce
   three consecutive complete samples. A bad read or a gap over 100 ms
   restarts the count. The six-second deadline allows for late samples.
3. Enter CONFIGMODE and request the external crystal. Wait at least 600 ms
   before polling clock status and verifying the clock selection. Then request
   NDOF and observe one second of complete samples. On failure, restore the
   internal clock and the complete configuration and observe one second of samples.
4. If local recovery still fails, allow a five-second window for late samples.
   Verify the configuration again if a continuous second of samples arrives.
   If verification fails or samples fail to return, the switch build uses
   `ESP.restart()` once per power session. The usual startup path restores
   the reference defaults in RAM. The button build requires a physical wake.

Verification errors and missed reads are retried across scheduler ticks.
Register transitions have individual deadlines as well as a phase deadline.
The firmware gives at least 20 ms for entry into CONFIGMODE and 10 ms for
entry into NDOF. See [Bosch BNO055 datasheet, table 3-6 and §5.5](https://www.bosch-sensortec.com/media/boschsensortec/downloads/datasheets/bst-bno055-ds000.pdf)
and [Bosch AN007, Power On and Reset](https://www.bosch-sensortec.com/media/boschsensortec/downloads/application_notes_1/bst-bno055-an007.pdf#page=4).

AxioDebug keeps the 10 ms scheduler and reserves an HTTP service opportunity
after 20 ms without the normal budget. Wire transactions and other work can
delay the loop. The HTTP trace covers calls to the server and listener state.
Client response delivery must be observed separately.

## Open in Arduino IDE

From the Axio repository, generate the IDE sketch and ZIP with:

```sh
python3 -B scripts/package_axio_debug.py
```

For the C3 switch build that resumes OSC automatically, use:

```sh
python3 -B scripts/package_axio_debug.py --controls switch --osc-resume
```

The command prints the generated `AxioDebug.ino` and ZIP paths under
`.build/axio-debug/`. Open the generated sketch, or extract the entire ZIP and
open `AxioDebug/AxioDebug.ino`. Keep its `src` directory beside the sketch. The
default package inherits `hardware_config.h` from the current working source
(currently switch-only). Use `--controls button` for the older button-only
assembly. Choose the board fitted to the tracker, **XIAO ESP32C3** or **XIAO
ESP32S3**, and use the same Arduino ESP32 3.3.12 core, libraries, partition and
board options as the regular Axio project. Enable **USB CDC On Boot** and set
**Erase All Flash Before Sketch Upload** to **Disabled**. The project options
are listed in `docs/getting-started.md` in the repository.

The USB `INFO` response identifies `AxioDebug` in both builds. The dashboard
shows `4.0.0-AxioDebug-OscResume` when automatic OSC resume is enabled.
The saved Axio network, AP and OSC stores are opened in
read-only mode in this build. Establish destinations and networks in the
normal firmware before switching builds. For rollback, open and upload the
regular `firmware/Axio/Axio.ino` with the same board options and flash erase
disabled.

## Collect evidence during rehearsal

1. Reproduce on battery with the normal tracker placement and costume. If
   possible, record incoming OSC at its existing receiver and note the time of
   the gesture and the dashboard outcome. The existing `tools/osc_receiver.py`
   can capture OSC when the configured UDP port is available to it.
2. Keep the tracker powered after the incident. Connect USB directly to the
   collector with Arduino Serial Monitor closed. The collector leaves DTR and
   RTS untouched and disables hangup on close. The host driver and USB
   hardware can still reset the board. AxioDebug keeps the last 64 events in
   RTC memory across software restart, USB reset and deep-sleep wake while
   that memory stays powered. A cold start starts a new log.

```sh
.venv/bin/python -B tools/axio_debug_log.py --port /dev/cu.usbmodemXXXX --output captures/axio-debug-rehearsal.json
```

The collector uses the project's existing pyserial dependency. Alternatively,
use the Arduino Serial Monitor at 115200 baud with a newline and send
`AXIO 1 DEBUG STATUS` and `AXIO 2 DEBUG EVENTS`. If a page reports `more: true`,
use `AXIO 3 DEBUG EVENTS <next_after>` with the cursor from that page. Requests
read the log without clearing it. Timestamps are microseconds since boot.
Each event carries a `boot_id`. The `boot` entry and `reset_reason` describe
the corresponding boot. `retained_events_at_boot` reports how many earlier
events the current boot found in RTC memory. When comparing against the Mac
clock, pair the collector's host timestamps with the tracker uptime for the
current boot only. In button mode the normal physical wake gesture may be needed after a
USB reset before the collector can read the retained log.

The trace writes one summary per recovery phase. Register snapshots are read
on successive scheduler ticks and are omitted when the bus or page could not
be verified. Successful sample windows end with a repeated check of NDOF,
fusion status and clock selection. The elapsed time runs to the phase
decision, including that final check when applicable. I²C error counts include
the diagnostic reads. Raw register values use `-1` for unavailable readings.
`failed_register` identifies the pending register on a transition timeout when
one was available. `failed_value` records the last unsuccessful readback of
a setting during a transition. `clock_source` reflects the sensor's clock
selection when clock status is available.

| Event or field | Interpretation |
| --- | --- |
| `bno_first_bad_sample` | First bad sample in the confirmed incident. Value `0` means an all-zero quaternion and `-1` means an I²C read error |
| `bno_phase_*` | Phase result with elapsed time, I²C errors, zero and complete sample counts, OPR_MODE, SYS_STATUS, SYS_ERR and clock registers. Value `1` passed, `0` timed out, or `-2` was interrupted by a power transition |
| `bno_reset_command` | BNO055 software reset write, with `1` for an ACK and `0` for a write error |
| `bno_*_first_complete` | First full sample in the named observation phase |
| `osc_latched_after_fault` | A confirmed fault muted OSC |
| `osc_auto_resume` | USB status field indicating whether this build resumes OSC after recovery |
| `osc_resume_ready` | A complete sample met the conditions to reopen OSC |
| `osc_first_datagram_after_recovery` | First OSC datagram accepted by the local network stack after recovery |
| `tracker_restart_requested` | Local recovery and the late observation window ended and the XIAO requested a restart |
| `tracker_restart_guard_active` | This boot retained the restart marker and OSC mute |
| `tracker_restart_samples_valid` | First complete IMU sample on the subsequent boot |
| `tracker_restart_used` | An automatic XIAO restart has been attempted in the current switch session |
| `forced_http_budgets` | Scheduler opportunities granted without the usual 3 ms of spare time |

The RTC layout changed with the addition of phase summaries. Export an older
build's log before replacing its firmware. Within the new build, repeated
sensor errors are aggregated and HTTP transition events are capped per boot.
The collector reports overwritten entries when the 64-event buffer fills.
