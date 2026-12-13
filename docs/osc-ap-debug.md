# OSC delivery over the Axio access point

## Reported behavior

A computer connected directly to Axio's Wi-Fi access point does not receive
OSC in its receiving application. The reporter confirmed that the configured
destination IP matches the computer's IP on the Axio AP network and observed
`Port Unreachable` in Wireshark. The failure was reported only when Axio was
the AP and the computer was its client. The packet capture and the exact
firmware build from the reported test are unavailable for this investigation.

## Current firmware behavior

The checked-in OSC transport requires a connected Wi-Fi station with an IPv4
address and suppresses OSC while the AP is enabled, including in simultaneous
AP and station mode. Its UDP socket binds to the station IP. [OSC transport](../firmware/Axio/src/transport/OscRuntime.cpp#L24-L43) · [Send checks](../firmware/Axio/src/transport/OscRuntime.cpp#L75-L82)

To connect the Wireshark observation to this code path, identify the installed
firmware and inspect the original UDP header quoted in the ICMP reply. Match
the quoted source IP, destination IP and UDP ports against Axio's actual AP IP
and the configured OSC route, and record which host emitted the ICMP reply.
If the computer emitted the reply for a matching datagram, check whether the
receiver was bound to that UDP port on the AP-facing IP and how the host firewall
handled the datagram.

## Reproduction and diagnosis

1. Record the board, firmware build, active AP and station state, Axio's AP IP,
   the computer's AP-facing IP and the configured destination UDP port. Connect
   the computer directly to Axio's AP.
2. Start the project's [OSC receiver](../tools/osc_receiver.py) on the
   computer's AP-facing IP and configured UDP port. Capture UDP and ICMP on
   that Wi-Fi interface and record USB `METRICS` before and after the same time
   window. Compare `udp_attempts` and `udp_queued` with `suspended_no_sta`,
   `suspended_ap` and `suspended_listener`. Save any captures under `captures/`.
   [USB commands](protocols.md#usb-diagnostics)
3. Repeat with Axio and the computer on the same station-mode LAN, using the
   same receiver and UDP port with the destination IP set to the computer's LAN
   address. Compare firmware counters, captured UDP and decoded OSC across the
   two runs.

## Future implementation and acceptance

Implement outbound OSC delivery to computers connected directly to Axio's Wi-Fi
access point, including when Axio has no station connection. Define how outbound
OSC selects the AP or station interface when both are active.

A successful hardware check requires the computer to decode OSC from Axio's AP
IP on the configured UDP port, with no matching `Port Unreachable` replies during
the run. Verify station-mode delivery before and after the AP transition.

| Check | Result | Evidence |
| --- | --- | --- |
| OSC delivery to a computer connected to Axio's AP | FAIL | User report. Wireshark displayed `Port Unreachable`. |
| AP transmit policy in the current OSC transport | PASS | Source review confirms the station requirement and the AP guard. |
| Hardware reproduction, packet correlation and station-mode control | NOT RUN | Pending a future debug session. |
