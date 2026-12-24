"""Board pin isolation and build/upload target selection; no hardware access."""
import os
from pathlib import Path
import shutil
import subprocess
import unittest

ROOT=Path(__file__).resolve().parents[1]


class BoardTargetTests(unittest.TestCase):
    def test_gpio_settings_are_independent_of_reported_board(self):
        build=ROOT/'.build/tests'
        build.mkdir(parents=True,exist_ok=True)
        library=Path(os.environ.get('BNO055_LIBRARY',str(Path.home()/'Documents/Arduino/libraries/Adafruit_BNO055')))
        for chip in ('C3','S3'):
            for profile in (f'XIAO_ESP32{chip}',f'ESP32{chip}_DEV'):
                with self.subTest(profile=profile):
                    source='#include "src/power/PowerConfig.h"\n#include "src/diagnostics/DiagnosticService.h"\n'
                    pins={'SDA_PIN':6,'SCL_PIN':7,'BATTERY_ADC_PIN':2,'POWER_SWITCH_PIN':5,
                          'BUTTON_PIN':-1,'FEEDBACK_LED_PIN':3,'FEEDBACK_LED_ACTIVE_LEVEL':1}
                    for name,value in pins.items():
                        source+=f'static_assert({name}=={value},"{name}");\n'
                    source+='static_assert(!AXIO_BUTTON_PRESENT && AXIO_SWITCH_PRESENT,"Current assembly");\n'
                    source+='static_assert(POWER_WAKE_PIN==POWER_SWITCH_PIN,"Switch wakes Axio");\n'
                    source+=f'int main(){{return strcmp(axio::BoardName,"{profile}");}}\n'
                    binary=build/('board_'+profile)
                    run=subprocess.run([shutil.which('c++'),'-std=c++11','-DARDUINO_ARCH_ESP32',
                                        f'-DCONFIG_IDF_TARGET_ESP32{chip}',f'-DARDUINO_{profile}',
                                        f'-DARDUINO_BOARD="{profile}"',
                                        '-I',str(library),'-I',str(ROOT/'firmware/Axio'),
                                        '-x','c++','-','-o',str(binary)],
                                       input=source,text=True,capture_output=True)
                    self.assertEqual(run.returncode,0,run.stderr)
                    subprocess.run([str(binary)],check=True)

    def test_build_and_upload_share_options_and_separate_artifacts(self):
        configurations=[]
        for board in ('c3','s3'):
            run=subprocess.run(['bash','-c','source scripts/board_config.sh\naxio_board_config "$1"\nprintf "%s\\n" "$FQBN" "$BOARD_OPTIONS" "$BUILD" "$OUTPUT"',
                                'board-test',board],cwd=ROOT,text=True,capture_output=True,check=True)
            fqbn,options,build,output=run.stdout.splitlines()
            self.assertEqual(fqbn,'esp32:esp32:XIAO_ESP32'+board.upper())
            self.assertIn('EraseFlash=none',options)
            self.assertIn('CDCOnBoot=default',options)
            configurations.append((build,output))
        self.assertNotEqual(configurations[0][0],configurations[1][0])
        self.assertNotEqual(configurations[0][1],configurations[1][1])

    def test_invalid_target_rejected_before_build(self):
        for args in (['scripts/compile.sh','--board','other'],
                     ['scripts/upload.sh','--board','other','--port','unused']):
            run=subprocess.run(['bash',*args],cwd=ROOT,capture_output=True,text=True)
            self.assertEqual(run.returncode,2,run.stdout+run.stderr)
            self.assertIn('FAIL:',run.stderr)

    def test_obsolete_baseline_option_rejected_before_build(self):
        for board in ('c3','s3'):
            with self.subTest(board=board):
                run=subprocess.run(['bash','scripts/compile.sh','--board',board,'--baseline'],
                                   cwd=ROOT,capture_output=True,text=True)
                self.assertEqual(run.returncode,2,run.stdout+run.stderr)
                self.assertIn('Usage:',run.stderr)
