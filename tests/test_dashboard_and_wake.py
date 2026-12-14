"""Dashboard HTTP limits, battery measurements and power transitions on the host."""
import os
from pathlib import Path
import shutil
import subprocess
import unittest
ROOT=Path(__file__).resolve().parents[1]
class DashboardAndWakeTests(unittest.TestCase):
    def test_low_wake_mode_and_short_press_rejection(self):
        for board,switch in ((board,switch) for board in ('c3','s3') for switch in (0,1)):
            with self.subTest(board=board,switch=switch):
                binary=ROOT/(f'.build/tests/wake_runtime_{board}_{switch}')
                binary.parent.mkdir(parents=True,exist_ok=True)
                switch_pin=(2 if board=='s3' else 4) if switch else -1
                defines=['-DBUTTON_PIN=D3',f'-DPOWER_SWITCH_PIN={switch_pin}',
                         '-DAXIO_POWER_MODE=AXIO_POWER_BUTTON','-DCONFIG_IDF_TARGET_ESP32'+board.upper()]
                result=subprocess.run([shutil.which('c++'),'-std=c++11','-Wall','-Wextra','-Werror',*defines,
                                       '-I',str(ROOT/'tests/stubs/runtime'),'-I',str(ROOT/'tests/stubs'),'-I',str(ROOT/'firmware/Axio'),
                                       str(ROOT/'tests/wake_runtime_harness.cpp'),
                                       str(ROOT/'firmware/Axio/src/power/FeedbackLedRuntime.cpp'),'-o',str(binary)],capture_output=True,text=True)
                self.assertEqual(result.returncode,0,result.stderr)
                subprocess.run([str(binary)],check=True,timeout=3)

    def test_http_budgets_origin_token_timeout_and_battery_math(self):
        binary=ROOT/'.build/tests/dashboard_http'
        binary.parent.mkdir(parents=True,exist_ok=True)
        subprocess.run([shutil.which('c++'),'-std=c++11','-Wall','-Wextra','-Werror',
                        '-Wno-misleading-indentation','-I',str(ROOT/'firmware/Axio'),
                        str(ROOT/'tests/dashboard_http_harness.cpp'),'-o',str(binary)],check=True,capture_output=True,text=True)
        subprocess.run([str(binary)],check=True,capture_output=True,text=True)

    def test_dashboard_routes_acknowledgements_and_power_sequence(self):
        binary=ROOT/'.build/tests/dashboard_service'
        library=Path(os.environ.get('BNO055_LIBRARY', str(Path.home()/'Documents/Arduino/libraries/Adafruit_BNO055')))
        p=subprocess.run([shutil.which('c++'),'-std=c++11','-Wall','-Wextra','-Werror',
                        '-Wno-misleading-indentation','-I',str(library),'-I',str(ROOT/'firmware/Axio'),
                        str(ROOT/'tests/dashboard_service_harness.cpp'),'-o',str(binary)],capture_output=True,text=True)
        self.assertEqual(p.returncode,0,p.stderr)
        p=subprocess.run([str(binary)],capture_output=True,text=True)
        self.assertEqual(p.returncode,0,p.stderr)
        self.assertEqual(p.stdout.strip(),'PASS')
