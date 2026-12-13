# OSC delivery over the Axio access point

## Reported behavior

A computer connected directly to Axio's Wi-Fi access point does not receive
OSC in its receiving application. The reporter confirmed that the configured
destination IP matches the computer's IP on the Axio AP network and observed
`Port Unreachable` in Wireshark. The failure was reported only when Axio was
the AP and the computer was its client. The packet capture and the exact
firmware build from the reported test are unavailable for this investigation.

## Routing and transition

The previous transport required a station IPv4 connection and suppressed OSC
while the AP was enabled. The updated transport binds the existing UDP socket
to the AP's IPv4 address during fallback and uses an ephemeral source port.
When STA obtains an IPv4 address, Axio shuts down the AP. OSC can pause during
the change, including while Axio retries an unsuccessful AP shutdown.
After the AP closes, OSC resumes from the STA address and the configured
listener port. [OSC transport](../firmware/Axio/src/transport/OscRuntime.cpp)

If Wireshark shows `Port Unreachable`, inspect the original UDP header quoted
in the ICMP reply. Match the quoted source IP, destination IP and UDP ports
against Axio's actual AP IP
and the configured OSC route, and record which host emitted the ICMP reply.
If the computer emitted the reply for a matching datagram, check whether the
receiver was bound to that UDP port on the AP-facing IP and how the host firewall
handled the datagram.

## Reproduction and diagnosis

1. Record the board, firmware build, STA state, Axio's STA IP, the computer's
   LAN IP and the configured destination UDP port. Verify OSC reception on the
   shared Wi-Fi network before the transition.
2. Start the project's [OSC receiver](../tools/osc_receiver.py) on the
   computer's AP-facing IP and configured UDP port after connecting the
   computer to Axio's AP. Set that IP as the OSC destination. Record Axio's
   AP IP and verify STA is disconnected. Capture UDP and ICMP on
   that Wi-Fi interface and record USB `METRICS` before and after the same time
   window. Compare `udp_attempts` and `udp_queued` with `suspended_no_sta`,
   `suspended_ap` and `suspended_listener`. Save any captures under `captures/`.
   [USB commands](protocols.md#usb-diagnostics)
3. After the AP shuts down, repeat on the same station-mode LAN, using the
   same receiver and UDP port with the destination IP set to the computer's LAN
   address. Compare firmware counters, captured UDP and decoded OSC across the
   three runs.

## Hardware acceptance

A successful hardware check requires the computer to decode OSC from Axio's AP
IP on the configured UDP port while STA is disconnected, with no matching
`Port Unreachable` replies during the run. Verify station-mode delivery before
and after the AP transition. A pause between modes is acceptable.

| Check | Result | Evidence |
| --- | --- | --- |
| OSC delivery on the originally reported firmware | FAIL | User report. Wireshark displayed `Port Unreachable`. |
| AP fallback, pause during the change and return to STA | PASS | Host simulation checks the bound IP, destination port, OSC payload and listener activation after the AP closes. |
| Full host suite | PASS | 126 tests and 1,345 unchanged math vectors. Existing GCC 15 misleading-indentation warnings were allowed for the host run. |
| JavaScript syntax, embedded assets and patch whitespace | PASS | The packaged HTML, CSS and JavaScript decompress to their source files. |
| Firmware build commands for C3, S3 and baseline | FAIL | Arduino CLI is unavailable in this environment. |
| Firmware compilation, upload and receiver capture | NOT RUN | Requires the Arduino toolchain and an authorized XIAO session. |
