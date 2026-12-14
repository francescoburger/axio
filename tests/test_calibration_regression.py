"""Check production calibration against fixed outputs and a Python oracle."""
import hashlib
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / 'tests' / 'fixtures'
PHASE0_SHA256 = 'cd691c07569147757c55a241d60fb5986ee9b97d60e408c0ea818a6afccf48d0'


def f32(x):
    return struct.unpack('f', struct.pack('f', x))[0]


def cpp_remainder(n, d):
    # Python % does not reproduce C++ remainder for negative numerators.
    return n - math.trunc(n / d) * d


def reference(v):
    a, b, c, d = v[:4]
    offset = (a, -b, -c, -d)
    yaw_offset = int(v[4])
    e, f, g, h = v[7:11]
    a, b, c, d = offset
    q = list(map(f32, (a*e-b*f-c*g-d*h, a*f+b*e+c*h-d*g,
                         a*g-b*h+c*e+d*f, a*h+b*g-c*f+d*e)))
    w, x, y, z = q
    yaw = f32((cpp_remainder(int(v[11])-yaw_offset+360+180, 360)/360.0)*2-1)
    pitch = f32(int(v[12])/90.0)
    roll = f32((-1*int(v[13]))/180.0)
    acc = list(map(f32, v[14:17]))
    # Each original matrix product/sum is float, evaluated left to right.
    mul = lambda a, b: f32(a*b)
    add = lambda a, b: f32(a+b)
    sub = lambda a, b: f32(a-b)
    twice = lambda a, b: mul(mul(2, a), b)
    diag = lambda a, b: sub(sub(1, twice(a, a)), twice(b, b))
    matrix = ((diag(y,z), sub(twice(x,y),twice(w,z)), add(twice(x,z),twice(w,y))),
              (add(twice(x,y),twice(w,z)), diag(x,z), sub(twice(y,z),twice(w,x))),
              (sub(twice(x,z),twice(w,y)), add(twice(y,z),twice(w,x)), diag(x,y)))
    world = [add(add(mul(row[0], acc[0]), mul(row[1], acc[1])), mul(row[2], acc[2])) for row in matrix]
    return list(offset)+[yaw_offset]+q+[yaw,pitch,roll]+[f32(t/35.0) for t in acc+world]+[f32(int(t)/1500.0) for t in v[17:20]]


class CalibrationRegressionTests(unittest.TestCase):
    def test_frozen_phase0_fixture_and_pins(self):
        fixture = (FIXTURES / 'phase0-Axio.ino').read_bytes()
        self.assertEqual(hashlib.sha256(fixture).hexdigest(), PHASE0_SHA256)
        source = '''
#include "hardware_config.h"
static_assert(SDA_PIN == 6, "XIAO ESP32C3 SDA");
static_assert(SCL_PIN == 7, "XIAO ESP32C3 SCL");
static_assert(BNO055_I2C_ADDRESS == 0x29, "BNO055 address");
'''
        result = subprocess.run([shutil.which(os.environ.get('CXX', 'c++')), '-std=c++11', '-fsyntax-only',
                                 '-DCONFIG_IDF_TARGET_ESP32C3', '-I', str(ROOT/'tests/stubs'),
                                 '-I', str(ROOT/'firmware/Axio'), '-x', 'c++', '-'],
                                input=source, text=True, capture_output=True)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_production_calibration_matches_fixed_outputs(self):
        compiler = shutil.which(os.environ.get('CXX', 'c++'))
        self.assertIsNotNone(compiler, 'Install the macOS C++ tools first')
        library = Path(os.environ.get('BNO055_LIBRARY', str(Path.home()/'Documents/Arduino/libraries/Adafruit_BNO055')))
        self.assertTrue((library/'utility/imumaths.h').is_file(), 'Set BNO055_LIBRARY to the Adafruit BNO055 1.6.4 library')
        build = ROOT / '.build' / 'tests'
        build.mkdir(parents=True, exist_ok=True)
        executable = build / 'core_math'
        subprocess.run([compiler, '-std=c++11', '-O0', '-ffp-contract=off', '-I', str(library),
                        '-I', str(ROOT / 'firmware/Axio'), str(ROOT / 'tests/core_math_harness.cpp'),
                        '-o', str(executable)], check=True, capture_output=True, text=True)
        vectors = [line.split(' | ') for line in (FIXTURES / 'calibration-vectors.txt').read_text().splitlines()]
        self.assertEqual(len(vectors), 1345)
        inputs = '\n'.join(case for case, _ in vectors) + '\n'
        run = subprocess.run([str(executable)], input=inputs, text=True, capture_output=True, check=True)
        rows = run.stdout.splitlines()
        self.assertEqual(len(rows), len(vectors))
        for index, (row, (case, fixed_row)) in enumerate(zip(rows, vectors)):
            input_values = list(map(float, case.split()))
            self.assertEqual(len(input_values), 20, f'case {index}')
            actual = list(map(float, row.split()))
            fixed = list(map(float, fixed_row.split()))
            oracle = reference(input_values)
            self.assertEqual(len(actual), len(oracle), f'case {index}')
            self.assertEqual(len(fixed), len(oracle), f'case {index}')
            for column, (value, expected, calculated) in enumerate(zip(actual, fixed, oracle)):
                location = f'case {index}, column {column}'
                self.assertEqual(value.hex(), expected.hex(), location)
                self.assertAlmostEqual(value, calculated, delta=max(1e-7, abs(calculated)*2e-6), msg=location)
        print(f'PASS: {len(vectors)} vectors match fixed Axio outputs and the Python oracle')

    def test_known_edges(self):
        base = [1,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0]
        self.assertEqual(reference(base)[9:12], [0,0,0])
        base[11] = 180
        self.assertEqual(reference(base)[9], -1)
        base[11] = 359.99
        self.assertAlmostEqual(reference(base)[9], f32(-1/180))
        base[11] = -900
        self.assertEqual(reference(base)[9], -1)  # -360 % 360 == 0
        base[11] = -901
        self.assertLess(reference(base)[9], -1)  # Negative C++ remainder
        base[0] = base[7] = 2
        self.assertEqual(reference(base)[5], 4)  # Conjugate, no inverse/normalization


if __name__ == '__main__':
    unittest.main()
