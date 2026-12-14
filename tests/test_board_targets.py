"""Board pin isolation and build/upload target selection; no hardware access."""
from pathlib import Path
import shutil
import subprocess
import unittest

ROOT=Path(__file__).resolve().parents[1]


class BoardTargetTests(unittest.TestCase):
    def test_pad_mapping_and_reported_board(self):
        build=ROOT/'.build/tests'
        build.mkdir(parents=True,exist_ok=True)
        for chip,profiles in (
            ('C3',{'XIAO_ESP32C3':(6,7,5,2),'ESP32C3_DEV':(8,9,5,0)}),
            ('S3',{'XIAO_ESP32S3':(5,6,4,1),'ESP32S3_DEV':(8,9,4,1)}),
        ):
            for profile,pins in profiles.items():
                with self.subTest(profile=profile):
                    source='#include "hardware_config.h"\n#include <cstring>\n'
                    for name,value in zip(('SDA_PIN','SCL_PIN','POWER_SWITCH_PIN','BATTERY_ADC_PIN'),pins):
                        source+=f'static_assert({name}=={value},"{name}");\n'
                    led_pin,led_active=(21,0) if chip=='S3' else (3,1)
                    source+=f'static_assert(FEEDBACK_LED_PIN=={led_pin},"LED pin");\n'
                    source+=f'static_assert(FEEDBACK_LED_ACTIVE_LEVEL=={led_active},"LED polarity");\n'
                    source+='static_assert(!AXIO_BUTTON_PRESENT && AXIO_SWITCH_PRESENT,"Current assembly");\n'
                    source+='static_assert(POWER_WAKE_PIN==POWER_SWITCH_PIN,"Switch wakes Axio");\n'
                    source+=f'int main(){{return std::strcmp(AXIO_BOARD_NAME,"{profile}");}}\n'
                    binary=build/('board_'+profile)
                    run=subprocess.run([shutil.which('c++'),'-std=c++11','-DARDUINO_ARCH_ESP32',
                                        f'-DCONFIG_IDF_TARGET_ESP32{chip}',f'-DARDUINO_{profile}',
                                        f'-DARDUINO_BOARD="{profile}"','-I',str(ROOT/'tests/stubs'),
                                        '-I',str(ROOT/'firmware/Axio'),'-x','c++','-','-o',str(binary)],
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
