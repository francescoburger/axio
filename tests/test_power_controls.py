"""Assembly errors, actual wake adapters and switch shutdown with fake hardware."""
from pathlib import Path
import shutil
import subprocess
import unittest
from support_dashboard_build import build
from test_dashboard_runtime import DashboardHttpCase

ROOT=Path(__file__).resolve().parents[1]

class PowerControlTests(unittest.TestCase):
    def test_assembly_configuration_matrix(self):
        for board in ('c3','s3'):
            switch_pin=2 if board=='s3' else 4
            chip_define='-DCONFIG_IDF_TARGET_ESP32'+board.upper()
            for button,switch,mode,valid in (
                ('D3',-1,1,True),(-1,switch_pin,2,True),('D3',switch_pin,1,True),('D3',switch_pin,2,True),
                (-1,-1,1,False),(-1,-1,2,False),(-1,switch_pin,1,False),('D3',-1,2,False),
                ('D3',switch_pin,3,False),(-2,switch_pin,2,False),('D3',-2,1,False)):
                with self.subTest(board=board,button=button,switch=switch,mode=mode):
                    result=subprocess.run([shutil.which('c++'),'-std=c++11','-fsyntax-only',chip_define,
                        f'-DBUTTON_PIN={button}',f'-DPOWER_SWITCH_PIN={switch}',f'-DAXIO_POWER_MODE={mode}',
                        '-I',str(ROOT/'tests/stubs'),'-I',str(ROOT/'firmware/Axio'),'-x','c++','-'],
                        input='#include "hardware_config.h"\n',capture_output=True,text=True)
                    self.assertEqual(result.returncode==0,valid,result.stderr)
                    if not valid:self.assertIn('error:',result.stderr)
            for pin in (-2,30,5 if board=='c3' else 4,3 if board=='c3' else 21):
                with self.subTest(board=board,conflicting_pin=pin):
                    result=subprocess.run([shutil.which('c++'),'-std=c++11','-fsyntax-only',chip_define,
                        '-DBUTTON_PIN=D3',f'-DPOWER_SWITCH_PIN={pin}',
                        '-I',str(ROOT/'tests/stubs'),'-I',str(ROOT/'firmware/Axio'),'-x','c++','-'],
                        input='#include "hardware_config.h"\n',capture_output=True,text=True)
                    self.assertNotEqual(result.returncode,0,result.stderr)

    def test_button_power_with_both_controls_ignores_asserted_switch(self):
        for board in ('c3','s3'):
            with self.subTest(board=board):
                switch_pin=2 if board=='s3' else 4
                runtime=build(board=board,defines=['BUTTON_PIN=D3',
                    f'POWER_SWITCH_PIN={switch_pin}','AXIO_POWER_MODE=AXIO_POWER_BUTTON'],suffix='_both_button')
                result=subprocess.run([str(runtime),'--sleep-button-offline'],capture_output=True,text=True,timeout=5)
                self.assertEqual(result.returncode,0,result.stderr)
                self.assertIn('PASS: physical long press',result.stdout)

    def test_switch_boot_and_runtime_for_both_boards_and_button_presence(self):
        for board in ('c3','s3'):
            for button in (0,1):
                with self.subTest(board=board,button=button):
                    defines=['BUTTON_PIN=D3',f'POWER_SWITCH_PIN={2 if board=="s3" else 4}'] if button else []
                    binary=ROOT/f'.build/tests/switch_wake_{board}_{button}'
                    binary.parent.mkdir(parents=True,exist_ok=True)
                    command=[shutil.which('c++'),'-std=c++11','-Wall','-Wextra','-Werror',
                        '-DCONFIG_IDF_TARGET_ESP32'+board.upper(),*['-D'+d for d in defines],
                        '-I',str(ROOT/'tests/stubs/runtime'),'-I',str(ROOT/'tests/stubs'),'-I',str(ROOT/'firmware/Axio'),
                        str(ROOT/'tests/switch_wake_harness.cpp'),
                        str(ROOT/'firmware/Axio/src/power/FeedbackLedRuntime.cpp'),'-o',str(binary)]
                    result=subprocess.run(command,capture_output=True,text=True)
                    self.assertEqual(result.returncode,0,result.stderr)
                    subprocess.run([str(binary)],check=True,timeout=3)
                    runtime=build(board=board,defines=defines,suffix=f'_switch_{button}')
                    for case in ('offline','bad-imu','race'):
                        result=subprocess.run([str(runtime),'--power-switch-'+case],capture_output=True,text=True,timeout=5)
                        self.assertEqual(result.returncode,0,result.stderr)
                        self.assertIn('PASS: switch OFF',result.stdout)

class SwitchDashboardTests(DashboardHttpCase,unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.binary=build(defines=[],suffix='_switch_http')

    def test_switch_capabilities_calibration_and_sleep_rejection(self):
        self.assertEqual(self.snapshot()['controls'],
            {'button_present':False,'switch_present':True,'power_mode':'switch'})
        self.assertEqual(self.post('/api/command',{'command':'CALIBRATION'})[0],200)
        code,result=self.post('/api/control',{'action':'sleep','confirm':True})
        self.assertEqual(code,400)
        self.assertEqual(result['error'],'switch_controls_power')
        self.assertEqual(self.get('/api/power')[1]['state'],'idle')
