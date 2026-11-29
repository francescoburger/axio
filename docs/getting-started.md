# Getting started

## Hardware

Axio supports builds for the Seeed XIAO ESP32C3 and XIAO ESP32S3 with a
BNO055 at I²C address **0x29**. The C3 remains the default target. S3
hardware validation is [recorded separately](xiao-esp32s3.md) from successful
compilation.
All pin definitions are centralized in
[`hardware_config.h`](../firmware/Axio/hardware_config.h).

| Signal | XIAO pad | C3 GPIO | S3 GPIO | Firmware definition |
| --- | --- | --- | --- | --- |
| BNO055 SDA | D4 | 6 | 5 | `SDA_PIN` |
| BNO055 SCL | D5 | 7 | 6 | `SCL_PIN` |
| Button to GND, internal pull-up | D3 | 5 | 4 | `BUTTON_PIN`, active LOW |
| Power switch to GND, internal pull-up (current assembly) | D3 | 5 | 4 | `POWER_SWITCH_PIN`, LOW = on |
| Battery ADC input | A0 / D0 | 2 | 1 | `BATTERY_ADC_PIN` |
| Feedback LED | C3: D1; S3: onboard user LED | 3 | 21 | `FEEDBACK_LED_PIN` |

The current assembly replaces the D3 button with the switch, as requested by
the user. The switch circuit has not been tested on hardware. The original
button and other connections above were confirmed by the user. Match pad labels,
not C3 GPIO numbers, when moving the wiring to S3. The S3 mapping follows the
[Seeed pinout](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/).

For the C3 feedback LED, connect D1 / GPIO3 through a series resistor to the
LED anode, and connect its cathode to GND. This is an active-HIGH output on a
previously unassigned pin. S3 uses its onboard GPIO21 user LED, active LOW
according to [Seeed](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/).
Change `FEEDBACK_LED_PIN` and `FEEDBACK_LED_ACTIVE_LEVEL` in the appropriate
board branch of `hardware_config.h` for different LED wiring. The charging LED
is separate. See the [feedback patterns](user-guide.md#led-feedback).

Use a common ground and check the supply and logic levels for your BNO055
breakout. The battery voltage formula assumes the existing divider scales the
ADC input by two; this repository does not provide a complete battery or
charging circuit design. The ADC pin is a divider input, not a direct connection for
an arbitrary battery voltage.

The sensor configuration preserves axis remap P0 and the external crystal
setting from V1.1. The old reference sketch uses different I²C pins and remains
unchanged; build the main Axio sketch for the confirmed wiring above.

## Physical controls configuration

Set these assembly options at the top of `hardware_config.h` before building
with Arduino IDE or CLI. The current defaults are **switch present, button
absent**, with switch power control on the old D3 button pin.

| Assembly / power control | `AXIO_BUTTON_PRESENT` | `AXIO_SWITCH_PRESENT` | `AXIO_POWER_MODE` |
| --- | --- | --- | --- |
| Button only | 1 | 0 | `AXIO_POWER_BUTTON` |
| Switch only | 0 | 1 | `AXIO_POWER_SWITCH` |
| Both, button controls power | 1 | 1 | `AXIO_POWER_BUTTON` |
| Both, switch controls power | 1 | 1 | `AXIO_POWER_SWITCH` |

Unless explicitly set, `AXIO_POWER_MODE` selects the switch when present and
the button otherwise. Neither control present, a selected control absent,
invalid presence/mode values, and conflicting or unsupported switch pins
produce compilation errors. Override the board-specific `POWER_SWITCH_PIN`
definition for other wiring. With no button, the switch defaults to D3. With
both controls fitted, it defaults to a separate pin: C3 GPIO4/D2 or S3
GPIO2/D1. These alternate connections have not been electrically tested.
Use a deep-sleep-capable input without peripheral
conflicts (C3 GPIO0..5; S3 RTC GPIO0..21). Board strapping and electrical
constraints still apply; the compile checks do not validate a custom circuit.
The selected input uses LOW wake, following Espressif's
[C3 GPIO sleep API](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32c3/api-reference/system/sleep_modes.html)
and [S3 EXT0 API](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32s3/api-reference/system/sleep_modes.html#external-wakeup-ext0).

Connect the maintained switch between its configured pin and GND. Closed/LOW
means on; open/HIGH means off. This selects firmware deep sleep, not supply
disconnection. In switch mode the position also determines startup after power
restoration or reset, without a hold. A fitted button still performs reference
calibration on a short release, but its long press does not control power.
In button mode the switch does not control power. With no fitted button,
physical reference calibration is unavailable; dashboard, USB and OSC
calibration remain available while running. See [power behavior](user-guide.md#physical-button-and-sleep).

## Prerequisites

The scripts were developed on macOS. Builds need Arduino CLI, Python 3.9+ and
the versions recorded in [`toolchain.lock.json`](../toolchain.lock.json).
Host regression tests also need a C++ compiler and the Adafruit BNO055 headers.

| Component | Locked version |
| --- | --- |
| Arduino CLI | 1.5.1 |
| ESP32 Arduino core | 3.3.12 |
| Adafruit BNO055 | 1.6.4 |
| Adafruit Unified Sensor | 1.1.15 |
| Adafruit BusIO | 1.17.4 |
| OSC (CNMAT) | 4.0.0 |
| WiFiManager | 2.0.17 |

WiFiManager remains in the locked dependencies for historical source builds.
Current connectivity uses Axio's own manager. WiFi, DNSServer, WiFiClient,
WiFiUdp, Preferences and Wire come with the ESP32 core. No web framework or
Python package is required for the host suite or OSC capture tools.

If preparing a new development machine, the following are explicit setup
commands. They require network access and write to the Arduino user profile;
the repository's build scripts never install dependencies automatically.

```sh
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@3.3.12 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli lib update-index
arduino-cli lib install 'Adafruit Unified Sensor@1.1.15' 'Adafruit BusIO@1.17.4' 'Adafruit BNO055@1.6.4' 'OSC@4.0.0' 'WiFiManager@2.0.17'
```

Install Arduino CLI 1.5.1 separately if needed. On macOS, a missing C++ compiler
can be supplied by the Command Line Tools (`xcode-select --install`).

## Build and test

Run from your clone's root directory:

```sh
python3 -B scripts/check_toolchain.py
bash scripts/compile.sh
python3 -B -m unittest discover -s tests -v
```

The toolchain check fails on missing or mismatched versions. Build artifacts
are written to `.build/artifacts/`, with cache and temporary files under
`.build/`. Firmware compilation also packages the dashboard assets. No upload
is performed by these commands.

The build uses FQBN `esp32:esp32:XIAO_ESP32C3`, CPU 160 MHz, 4 MB flash,
the default partition layout and enabled USB CDC. The scripts record all board
options explicitly. Matching versions improve reproducibility; they do not
guarantee identical binaries across hosts or detect locally modified libraries.

For the XIAO ESP32S3, build with:

```sh
bash scripts/compile.sh --board s3
```

This selects `esp32:esp32:XIAO_ESP32S3`, CPU 240 MHz, 8 MB flash,
`default_8MB` partitions, hardware USB CDC/JTAG with CDC enabled, and disabled
PSRAM. It writes separate output to `.build/s3/artifacts/` and build files to
`.build/s3/arduino/`. The S3 button uses RTC EXT0 LOW wake with an RTC pull-up;
the C3 retains its GPIO wake path. Button mode retains hold-to-wake; switch
mode arms the switch pin and starts directly when LOW.
See [Espressif's EXT0 documentation](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32s3/api-reference/system/sleep_modes.html#external-wakeup-ext0).
The historical `--baseline` build remains C3 only.

Host tests normally look for `imumaths` in
`~/Documents/Arduino/libraries/Adafruit_BNO055`. To use another installation:

```sh
BNO055_LIBRARY='/path/to/Adafruit_BNO055' python3 -B -m unittest discover -s tests -v
```

To compile the immutable historical sketch in a temporary Arduino folder:

```sh
bash scripts/compile.sh --baseline
```

This writes separate output to `.build/baseline-artifacts/` and leaves the
reference source unchanged.

## Arduino IDE

Open [`firmware/Axio/Axio.ino`](../firmware/Axio/Axio.ino), select
**XIAO_ESP32C3** or **XIAO_ESP32S3**, and use the same core and library versions. Set
**USB CDC On Boot: Enabled**. In the locked core, this corresponds to the CLI
option `CDCOnBoot=default`. With CDC disabled, `Serial` uses UART0 and the Axio
build rejects that configuration.

For S3, also select **USB Mode: Hardware CDC and JTAG**, **Upload Mode:
UART0 / Hardware CDC**, **CPU Frequency: 240 MHz**, **Flash Size: 8 MB**,
**Partition Scheme: Default with spiffs (3MB APP/1.5MB SPIFFS)** and
**PSRAM: Disabled** to match the script. Keep **Erase All Flash Before Sketch
Upload: Disabled**.

The generated `src/web/WebAssets.h` is included in the repository for IDE
builds. After editing the HTML/CSS/JavaScript sources, regenerate it first:

```sh
python3 -B scripts/package_web.py
```

## Upload and first connection

Uploading is a separate, intentional action. Select the actual USB port and
close Serial Monitor before running:

```sh
bash scripts/upload.sh --port /dev/cu.usbmodem2101
```

Replace the example port with your device's port. The script builds and uploads
with `EraseFlash=none`; it does not perform a factory reset. USB ports may
change after reset or upload.

For S3, use its actual USB port and select the board explicitly:

```sh
bash scripts/upload.sh --board s3 --port /dev/cu.usbmodem2101
```

The script builds the S3 firmware before upload and uses only the S3 artifact
directory. It keeps `EraseFlash=none`. `INFO` and the existing dashboard report
the selected board name.

In button mode, after upload or any reset, Axio stays logically off. With power available,
release D3, then hold it for about 3 seconds to enable the tracker. USB
diagnostics and networking are available only after this accepted button wake.
USB may disappear in deep sleep; use the board's existing BOOT/RESET download
procedure if a later upload cannot reach the port. See
[power behavior and hardware limits](button-boot-validation.md).
In switch mode, LOW starts the application and HIGH returns it to deep sleep
before initializing application services.

With no usable saved network, the WPA2 fallback AP is requested after about
15 seconds offline. Join `Axio-<Tracker ID>` using the default password
`12345678` (or your saved AP password), then open `http://192.168.4.1/` manually.
The AP closes once STA connects. Continue with the
[network and dashboard instructions](user-guide.md).

## Optional USB tools

Real USB tests require `pyserial`; install it only if you need those tools:

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r tools/requirements-hardware.txt
.venv/bin/python -B tools/hardware_test.py --list-ports
.venv/bin/python -B tools/hardware_test.py --port /dev/cu.usbmodem2101 --metrics-seconds 10 --report captures/usb-01.json
```

This test does not upload, calibrate the reference or reset metrics by default.
Use a new report filename each time. Missing hardware/prerequisites produce
NOT RUN (exit 2); failed checks produce exit 1. Optional state-changing flags
are described by `--help` and in [Testing and benchmarks](benchmarks.md).
