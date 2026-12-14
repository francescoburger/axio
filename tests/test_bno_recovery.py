"""Exercise production sensor recovery and its bounded diagnostic trace."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class BnoRecoveryTests(unittest.TestCase):
    def test_sensor_recovery_and_bounded_http_trace(self):
        build = ROOT / '.build' / 'tests'
        build.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='bno-recovery-', dir=build) as path:
            binary = Path(path) / 'probe'
            subprocess.run(['c++', '-std=c++11', '-Wall', '-Wextra', '-Werror',
                            '-I', str(ROOT / 'firmware' / 'Axio' / 'src'),
                            str(ROOT / 'tests' / 'bno_recovery_harness.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)
