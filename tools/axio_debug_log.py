#!/usr/bin/env python3
"""Save the read-only Axio recovery log over USB."""

import argparse
import json
from pathlib import Path
import sys
import termios
import time

from hardware_test import Client, ProtocolError


def collect(client):
    requested_at = time.time_ns()
    before = client.request('DEBUG STATUS')
    received_at = time.time_ns()
    if before.get('variant') not in ('Axio', 'AxioDebug'):
        raise ProtocolError('Expected Axio or AxioDebug recovery diagnostics')

    ceiling = before['newest_event']
    cursor = before['oldest_event'] - 1
    overwritten_before = cursor > 0
    overwritten_during = False
    events = []
    while cursor < ceiling:
        page = client.request(f'DEBUG EVENTS {cursor}')
        next_cursor = page['next_after']
        if next_cursor <= cursor:
            raise ProtocolError('Event cursor did not advance')
        overwritten_during |= page['lost_older_events']
        events.extend(event for event in page['events'] if cursor < event['id'] <= ceiling)
        cursor = next_cursor

    after = client.request('DEBUG STATUS')
    if (after.get('boot_id') != before.get('boot_id')
            or after['uptime_us'] < before['uptime_us'] or after['newest_event'] < ceiling):
        raise ProtocolError('Tracker restarted during export')
    return {
        'schema': 1,
        'status_requested_unix_ns': requested_at,
        'status_received_unix_ns': received_at,
        'status_before': before,
        'status_after': after,
        'older_events_overwritten': overwritten_before,
        'events_overwritten_during_export': overwritten_during,
        'events': events,
    }


def open_log_port(serial, path):
    class LogPort(serial.Serial):
        # pyserial normally writes the handshake lines separately on open.
        # Leave their state alone for the ESP32 USB Serial/JTAG connection.
        def _update_dtr_state(self):
            pass

        def _update_rts_state(self):
            pass

        def _reconfigure_port(self, force_update=False):
            super()._reconfigure_port(force_update)
            settings = termios.tcgetattr(self.fd)
            if settings[2] & termios.HUPCL:
                settings[2] &= ~termios.HUPCL
                termios.tcsetattr(self.fd, termios.TCSANOW, settings)

    return LogPort(port=path, baudrate=115200, timeout=0.05, write_timeout=3, exclusive=True)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True, help='Explicit serial port, such as /dev/cu.usbmodem101')
    parser.add_argument('--output', type=Path, required=True, help='New JSON capture file')
    args = parser.parse_args(argv)
    if args.output.exists():
        parser.exit(1, f'FAIL: Output already exists: {args.output}\n')

    try:
        import serial
    except ImportError:
        parser.exit(1, 'FAIL: Run with the project Python environment that has pyserial.\n')

    try:
        with open_log_port(serial, args.port) as port:
            report = collect(Client(port, timeout=3))
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with args.output.open('x', encoding='utf-8') as output:
            json.dump(report, output, indent=2, allow_nan=False)
            output.write('\n')
    except (OSError, ProtocolError, KeyError, TypeError, ValueError) as error:
        parser.exit(1, f'FAIL: {error}\n')
    print(f'PASS: saved {len(report["events"])} {report["status_before"]["variant"]} events to {args.output}')
    if report['older_events_overwritten'] or report['events_overwritten_during_export']:
        print('Some older events had already been overwritten.', file=sys.stderr)
    status = report['status_before']
    if status.get('reset_reason') == 11 and not status.get('retained_events_at_boot'):
        print('The USB reset left no retained events from the preceding boot.', file=sys.stderr)


if __name__ == '__main__':
    main()
