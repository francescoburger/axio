"""Exercise the production fallback AP policy and credential store on the host."""
import os
from pathlib import Path
import shutil
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ApTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.binary = ROOT / '.build' / 'tests' / 'ap'
        cls.binary.parent.mkdir(parents=True, exist_ok=True)
        compiler = shutil.which(os.environ.get('CXX', 'c++'))
        result = subprocess.run([compiler, '-std=c++11', '-Wall', '-Wextra', '-Werror',
                                 '-I', str(ROOT / 'firmware/Axio'), str(ROOT / 'tests/ap_harness.cpp'),
                                 '-o', str(cls.binary)], capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError(result.stderr)

    def case(self, name):
        result = subprocess.run([str(self.binary), name], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), 'PASS')

    def test_fixed_password_migration_reboot_corruption_explicit_restore(self):
        self.case('credentials')

    def test_secret_storage_unavailable_write_and_readback_fail_closed(self):
        self.case('failures')

    def test_fallback_15s_rollover_sta_shutdown_and_stop_retry(self):
        self.case('lifecycle')

    def test_ap_failed_start_timeout_bounded_retry_no_open_fallback(self):
        self.case('retry')


if __name__ == '__main__':
    unittest.main()
