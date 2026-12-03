import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from axio_debug_log import ProtocolError, collect, open_log_port, termios


class AxioDebugTests(unittest.TestCase):
    def test_sensor_recovery_and_bounded_http_trace(self):
        build = ROOT / '.build' / 'tests'
        build.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='axio-debug-', dir=build) as path:
            binary = Path(path) / 'probe'
            subprocess.run(['c++', '-std=c++11', '-Wall', '-Wextra', '-Werror',
                            '-I', str(ROOT / 'firmware' / 'Axio' / 'src'),
                            str(ROOT / 'tests' / 'axio_debug_harness.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_usb_export_preserves_original_log_window(self):
        before = {'variant': 'AxioDebug', 'uptime_us': 500, 'oldest_event': 2, 'newest_event': 4}
        after = dict(before, uptime_us=600, newest_event=5)
        client = Mock()
        client.request.side_effect = [before,
                                      {'next_after': 3, 'lost_older_events': True, 'events': [{'id': 3}]},
                                      {'next_after': 5, 'lost_older_events': False, 'events': [{'id': 4}, {'id': 5}]},
                                      after]
        capture = collect(client)
        self.assertEqual([event['id'] for event in capture['events']], [3, 4])
        self.assertTrue(capture['older_events_overwritten'])
        self.assertTrue(capture['events_overwritten_during_export'])
        self.assertEqual([call.args[0] for call in client.request.call_args_list],
                         ['DEBUG STATUS', 'DEBUG EVENTS 1', 'DEBUG EVENTS 3', 'DEBUG STATUS'])

    def test_export_detects_new_boot_with_retained_event_ids(self):
        before = {'variant': 'Axio', 'uptime_us': 500, 'boot_id': 3, 'oldest_event': 1, 'newest_event': 3}
        after = dict(before, uptime_us=600, boot_id=4, newest_event=4)
        client = Mock()
        client.request.side_effect = [before,
                                      {'next_after': 3, 'lost_older_events': False, 'events': [{'id': 3}]},
                                      after]
        with self.assertRaisesRegex(ProtocolError, 'restarted during export'):
            collect(client)

    def test_serial_open_leaves_handshake_lines_untouched(self):
        actions = []

        class FakeSerial:
            def __init__(self, **options):
                self.fd = 3
                self.options = options
                self._reconfigure_port(force_update=True)
                self._update_dtr_state()
                self._update_rts_state()

            def _reconfigure_port(self, force_update=False):
                actions.append('configured')

            def _update_dtr_state(self):
                actions.append('changed dtr')

            def _update_rts_state(self):
                actions.append('changed rts')

        with patch.object(termios, 'tcgetattr', return_value=[0, 0, termios.HUPCL, 0]), \
             patch.object(termios, 'tcsetattr') as set_attributes:
            port = open_log_port(SimpleNamespace(Serial=FakeSerial), '/dev/fake')
        self.assertEqual(actions, ['configured'])
        self.assertEqual(port.options['port'], '/dev/fake')
        set_attributes.assert_called_once_with(3, termios.TCSANOW, [0, 0, 0, 0])
