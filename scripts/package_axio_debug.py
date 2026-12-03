#!/usr/bin/env python3
"""Package an independent Arduino IDE sketch from the working Axio sources."""

import argparse
import hashlib
from pathlib import Path
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / 'firmware' / 'Axio'
DEBUG = ROOT / 'firmware' / 'debug'
OUTPUT = ROOT / '.build' / 'axio-debug'


def stage(controls, resume_osc=False):
    files = {
        path.relative_to(MAIN).as_posix(): path.read_bytes()
        for path in (MAIN / 'src').rglob('*')
        if path.is_file() and path.suffix in {'.cpp', '.h'}
    }
    files['hardware_config.h'] = b'#define AXIO_BUILD_DEBUG 1\n' + (MAIN / 'hardware_config.h').read_bytes()
    files['AxioDebug.ino'] = (MAIN / 'Axio.ino').read_bytes()

    def replace(name, original, changed):
        source = files[name].decode('utf-8')
        if source.count(original) != 1:
            raise ValueError(f'{name} no longer matches the debug overlay for {original!r}')
        files[name] = source.replace(original, changed, 1).encode('utf-8')

    if controls != 'current':
        button = int(controls == 'button')
        files['hardware_config.h'] = (
            f'#define AXIO_BUTTON_PRESENT {button}\n#define AXIO_SWITCH_PRESENT {1 - button}\n'.encode()
            + files['hardware_config.h']
        )
    if resume_osc:
        files['hardware_config.h'] = b'#define AXIO_DEBUG_RESUME_OSC 1\n' + files['hardware_config.h']

    dashboard = 'src/web/DashboardRuntime.cpp'
    replace(dashboard, '  configurationError=initializeDashboardOsc(discoveryHardware());\n',
            '  // Keep the original OSC configuration and skip the persistent migration.\n')
    replace(dashboard, '4.0.0-dev', '4.0.0-AxioDebug-OscResume' if resume_osc else '4.0.0-AxioDebug')
    replace('src/diagnostics/DiagnosticService.h', r'\"firmware\":\"Axio\"', r'\"firmware\":\"AxioDebug\"')

    for name, namespace in (
        ('src/transport/OscRuntime.cpp', 'axio-osc-v1'),
        ('src/connectivity/ConnectivityRuntime.cpp', 'axio-wifi-v1'),
        ('src/connectivity/ApRuntime.cpp', 'axio-ap-v1'),
    ):
        replace(name, f'prefs.begin("{namespace}",false)', f'prefs.begin("{namespace}",true)')

    replace('src/connectivity/ConnectivityManager.h',
            '      else if(journal.save(config))source="migrated";\n'
            '      else {storageError="migration_failed";source="legacy_volatile";}',
            '      else source="legacy_volatile";')
    replace('src/connectivity/FallbackAp.h',
            '    if(!store.available()){error="ap_nvs_unavailable";return;}\n'
            '    if(!store.exists()){replace();return;}\n'
            '    if(store.read(bytes,sizeof(bytes))!=sizeof(bytes)){error="ap_secret_invalid";return;}\n'
            '    if(valid(true)){replace();return;}\n'
            '    if(!valid()){error="ap_secret_invalid";return;}',
            '    if(store.available()&&store.exists()){\n'
            '      if(store.read(bytes,sizeof(bytes))!=sizeof(bytes)||(!valid()&&!valid(true))){\n'
            '        error="ap_secret_invalid";return;\n'
            '      }\n'
            '    }')
    files['README.md'] = (DEBUG / 'README.md').read_bytes()
    osc_policy = 'Resume after recovery' if resume_osc else 'Mute until power cycle'
    files['axio-debug-build.txt'] = (
        f'Build variant: AxioDebug\nPower controls: {controls}\nOSC policy: {osc_policy}\n'.encode()
    )
    return files


def package(controls, resume_osc=False):
    files = stage(controls, resume_osc)
    digest = hashlib.sha256()
    for name, contents in sorted(files.items()):
        digest.update(name.encode() + b'\0' + hashlib.sha256(contents).digest())
    variant = f'{controls}-osc-resume' if resume_osc else controls
    output = OUTPUT / f'{variant}-{digest.hexdigest()[:12]}'
    OUTPUT.mkdir(parents=True, exist_ok=True)
    sketch = output / 'AxioDebug'
    archive = output / 'AxioDebug.zip'
    if not output.exists():
        with tempfile.TemporaryDirectory(prefix='package-', dir=OUTPUT) as temporary:
            bundle = Path(temporary) / 'bundle'
            bundle.mkdir()
            with zipfile.ZipFile(bundle / archive.name, 'w', zipfile.ZIP_DEFLATED) as zipped:
                for name, contents in sorted(files.items()):
                    path = bundle / sketch.name / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_bytes(contents)
                    zipped.writestr(f'{sketch.name}/{name}', contents)
            bundle.rename(output)
    for name, contents in files.items():
        if (sketch / name).read_bytes() != contents:
            raise ValueError(f'Generated sketch was edited: {sketch / name}')
    with zipfile.ZipFile(archive) as zipped:
        if set(zipped.namelist()) != {f'{sketch.name}/{name}' for name in files}:
            raise ValueError(f'Unexpected contents in {archive}')
        if any(zipped.read(f'{sketch.name}/{name}') != data for name, data in files.items()):
            raise ValueError(f'Generated archive was edited: {archive}')
    return sketch, archive


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--controls', choices=('current', 'button', 'switch'), default='current',
                        help='Use the current assembly settings or select a button-only or switch-only board')
    parser.add_argument('--osc-resume', action='store_true',
                        help='Resume OSC automatically after verifying IMU recovery')
    args = parser.parse_args()
    try:
        sketch, archive = package(args.controls, args.osc_resume)
    except (OSError, ValueError, zipfile.BadZipFile) as error:
        parser.exit(1, f'FAIL: {error}\n')
    print(sketch / 'AxioDebug.ino')
    print(archive)


if __name__ == '__main__':
    main()
