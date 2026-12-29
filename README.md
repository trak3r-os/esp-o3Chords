# o3Chords

[![Native tests](https://github.com/trak3r-os/esp-o3Chords/actions/workflows/tests.yml/badge.svg)](https://github.com/trak3r-os/esp-o3Chords/actions/workflows/tests.yml)
[![Firmware build](https://github.com/trak3r-os/esp-o3Chords/actions/workflows/firmware.yml/badge.svg)](https://github.com/trak3r-os/esp-o3Chords/actions/workflows/firmware.yml)
[![License: CC BY-NC-SA 4.0](https://img.shields.io/badge/license-CC%20BY--NC--SA%204.0-lightgrey.svg)](https://creativecommons.org/licenses/by-nc-sa/4.0/)
[![ESP-IDF 5.5](https://img.shields.io/badge/ESP--IDF-5.5-red.svg)](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/)
[![Target: ESP32-S3](https://img.shields.io/badge/target-ESP32--S3-darkgreen.svg)](https://www.espressif.com/en/products/socs/esp32-s3)
[![PlatformIO](https://img.shields.io/badge/built%20with-PlatformIO-orange.svg)](https://platformio.org)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C.svg)](https://en.cppreference.com/w/cpp/17)
[![MIDI: USB + BLE](https://img.shields.io/badge/MIDI-USB%20%2B%20BLE-8A2BE2.svg)](docs/manual.md#connecting)

**[See it, hear it and try it at o3chords.com](https://o3chords.com/)** · [Manual](docs/manual.md) · [Build one](#hardware)

**A pocket chord instrument for the ESP32-S3.** Press a numbered key to play a
chord of the current key. Push the joystick to change that chord while it
sounds, to play it in a rhythm, or to improvise a melody over it. A 128×64 OLED
shows what is going on. The device has no synth of its own: everything goes out
as standard MIDI over USB and Bluetooth LE at the same time, so it plays any
DAW, soft synth or hardware module.

```
 ┌───────────┐                                      ┌──────────────┐
 │ 4×4 keys  │──┐                               ┌──▶│ USB MIDI     │
 └───────────┘  │   ┌────────────────────────┐  │   │ (TinyUSB)    │
 ┌───────────┐  ├──▶│ Engine                 │  │   └──────────────┘
 │ Joystick  │──┤   │  chords · voice leading│──┤
 └───────────┘  │   │  arp · pulse · solo    │  │   ┌──────────────┐
 ┌───────────┐  │   └────────────────────────┘  └──▶│ BLE MIDI     │
 │ Encoder + │──┘               │                   │ (NimBLE)     │
 │ CON / BAK │                  ▼                   └──────────────┘
 └───────────┘          ┌──────────────┐
                        │ OLED 128×64  │
                        └──────────────┘
```

| Play a chord | Morph it | Let it improvise |
|:---:|:---:|:---:|
| ![Play screen: the chord Cmaj7, its degree, its notes and a piano keyboard](docs/images/ui_play_chord.png) | ![Morph screen: C turned into Cmaj7 by pushing the stick up](docs/images/ui_morph.png) | ![Solo screen: the improvised melody drawn as a line](docs/images/ui_solo.png) |
| **Play it in rhythm** | **Choose a preset** | **Change settings** |
| ![Pulse screen: the 3-3-2 rhythm on the dial and its hits below](docs/images/ui_pulse.png) | ![The twelve presets laid out like the keypad](docs/images/ui_layer.png) | ![The Chords menu](docs/images/select_list_screen.png) |

<sub>Rendered from the firmware's own framebuffer by the native test suite
(`test/tools/golden_to_png.py`).</sub>

---

## Features

| Area | What you get |
|------|--------------|
| **Chords** | Seven chords on seven keys, in any key. 22 scales: seven modes and fifteen styles such as Jazz, Neo Soul, Bossa Nova and Flamenco |
| **Voice leading** | Off, Smooth or Common: picks inversions so that the notes move little, inside the octave you chose |
| **Voicings** | Close, Default, Drop 2, Drop 3, Open, Shell, Rootless and Guitar. Inversions by hand on two keys |
| **Playing** | Chord, strum (with four rhythms) or arpeggio (seven patterns, up to four octaves). Shot, Hold or Repeat. Roll, swing, humanize, accent |
| **Joystick: melody** | **Lead** walks a scale, **Solo** improvises in four styles while you steer, **Harp** strums strings tuned to the chord, **Bass** plays eight low notes |
| **Joystick: chords** | **Morph** changes the held chord, **Pulse** plays it in eight rhythms, **Colors** and **Discover** set the type of the next chords, **Voicings** spreads them |
| **Joystick: texture** | **Drone** holds chords, **Bend** bends to chord tones and adds vibrato, **Macro** sends two controllers |
| **Fast access** | Hold **0** for all twelve presets, tap tempo and BPM. Menus stay playable |
| **Clock** | Own tempo (20–300 BPM) or MIDI clock over USB or BLE |
| **MIDI** | USB device and BLE at once. USB host mode for a keyboard or synthesizer |
| **Screen** | A picture for every preset, a circle of fifths with ideas for key changes, a piano with the sounding notes |
| **Memory** | Settings save themselves, at a moment when nothing sounds |

---

## Quick start

1. **Build the hardware.** An ESP32-S3 DevKitC-1, a keypad, a joystick and an
   OLED module with the rotary encoder built in. See [Hardware](#hardware).
2. **Flash the firmware.**
   ```bash
   pio run -e esp32s3 -t upload
   ```
3. **Connect.** Plug in USB-C, or pair **o3Chords** over Bluetooth. Select it as
   a MIDI input in your DAW and arm a track on channel 1.
4. **Play.** Keys **1–7** play the chords of C major. Hold one and push the
   stick: the **Solo** preset improvises over it. Hold **0** and press **4** for
   Morph, and the stick changes the chord instead. **A**/**B** change
   the key, **C**/**D** the octave, **#** opens the menu. Hold **\*** to silence
   everything.

The [user manual](docs/manual.md) starts with a five-minute tour and covers
everything else.

---

## Hardware

| Component | Part |
|-----------|------|
| MCU | ESP32-S3 DevKitC-1 |
| Screen and encoder | One module: 1.3" 128×64 OLED (SH1106, I²C address 0x3C), EC11 rotary encoder with push switch, and the CON (confirm) and BAK (back) buttons |
| Keypad | 4×4 matrix, 16 keys |
| Joystick | Two-axis analog stick. A push switch is not needed: the encoder does its job |

Pin map, from [`src/config/pins.h`](src/config/pins.h):

| Signal | GPIO |
|--------|------|
| Module SDA / SCL (screen) | 8 / 9 |
| Module TRA / TRB / PSH (encoder A / B / push) | 4 / 5 / 6 |
| Module CON / BAK (buttons) | 7 / 14 |
| Joystick X / Y (ADC1 CH0 / CH1) | 1 / 2 |
| Keypad rows | 10, 11, 12, 13 |
| Keypad columns | 15, 16, 17, 18 |

> Power everything from 3.3 V. ESP32-S3 GPIOs are not 5 V tolerant.

> **Display offset.** `src/main.cpp` sets `col_offset = 2`, which suits the
> SH1106 of the 1.3" module. The same module also comes with a 0.96" SSD1306
> screen: for that one, or for an SSD1315, set both lines to 0. Otherwise the
> picture is shifted by two pixels.

> **Separate parts** work as well: a 128×64 I²C OLED, an encoder with push
> switch and two buttons, wired to the same pins.

A printable case for these parts (CadQuery source, STL and STEP) is in
[`enclosure/`](enclosure/): a base with a USB-C opening, a control panel for the
screen module and the joystick, and a panel for the keypad. [Print the fit test
first](enclosure/README.md).

| Exploded view | Control panel |
|:---:|:---:|
| ![Case, exploded view](docs/images/enclosure_exploded.png) | ![Control panel](docs/images/enclosure_controls.png) |

---

## Build and flash

Requires [PlatformIO](https://platformio.org). The platform is pinned to
`espressif32@6.13.0` (ESP-IDF 5.5.3); TinyUSB is vendored in `components/`, so
the build needs no component manager.

```bash
pio run -e esp32s3                     # build
pio run -e esp32s3 -t upload           # build and flash
pio device monitor -b 115200           # serial log

pio run -e esp32s3_keypadtest -t upload   # keypad wiring test, no app logic
```

If the board does not show up for flashing, hold key **D** (bottom right) while
powering on to enter USB download mode. Make sure the port you flash is the
o3Chords: other boards can enumerate as serial devices too.

Every push builds the firmware in CI; the binaries are attached to each run of
the **Firmware build** workflow.

Updating a device that already works? Read its flash first, so that you can go
back: the [hardware checklist](docs/hardware-checklist.md) has the command and
the order in which to check everything.

---

## Native tests

The core of the firmware (engine, configuration, navigation, joystick logic and
the OLED renderer) builds and runs on the host. The keypad, encoder, joystick
and display drivers run there against simulated hardware. USB, BLE and the feel
of the controls have to be checked on the device.

```bash
./test/run_tests.sh                    # configure, build and run every suite

# or step by step
cmake -B test/build -S test
cmake --build test/build -j
ctest --test-dir test/build --output-on-failure
```

52 suites, about 1,000 tests. Screens are pinned pixel-for-pixel by golden
snapshots in [`test/golden/`](test/golden/).

`test/build/screen_dump` renders the real OLED screens in the terminal:

```bash
cd test/build
./screen_dump               # list scenarios
./screen_dump play_idle     # print a screen's pixels
./screen_dump play_idle --calls  # list its draw calls instead
./screen_dump --voicing     # notes a few progressions sound in each voice-leading mode
python3 ../tools/contact_sheet.py sheet.png   # every screen on one picture (needs Pillow)
```

---

## Documentation

| Document | Content |
|----------|---------|
| [User manual](docs/manual.md) | Five-minute tour, key map, screens, clock, MIDI, saving, calibration, troubleshooting |
| [Joystick reference](docs/joystick-modes.md) | The twelve presets: what each direction does, and something to try |
| [Parameter reference](docs/parameters.md) | Every setting in menu order: range, factory value, effect |
| [Architecture](docs/architecture.md) | Main loop, state, live engine, MIDI, stored format, how to add presets |
| [Hardware checklist](docs/hardware-checklist.md) | First flash of a new firmware: backup, thirteen steps, what to expect |
| [Enclosure](enclosure/README.md) | 3D-printable case |

---

## Source layout

```
src/
├── main.cpp          hardware init and main loop
├── config/pins.h     GPIO map
├── drivers/          I²C, OLED, keypad, joystick, encoder, buttons, NVS storage
├── engine/           chords, voice leading, arpeggio, rhythms, improviser, scheduler, clock
├── midi/             router → USB device, USB host and BLE, with recovery after a lost link
├── app/              configuration, navigation, keypad, joystick presets
└── ui/               OLED renderer, joystick screens, widgets
test/
├── unit/             one suite per file
├── stubs/            host stand-ins for ESP-IDF, FreeRTOS and NimBLE
├── stubs_hw/         simulated GPIO, ADC and I²C for the driver tests
├── golden/           reference framebuffers
└── tools/            simulated instrument, screen_dump, contact_sheet, golden_to_png
components/           vendored TinyUSB and esp_tinyusb
enclosure/            CadQuery model, STL and STEP exports
```

---

## Status

CI builds the firmware and runs the native suite on every push. USB, BLE, the
panel and the feel of the stick can only be checked on real hardware; if
something misbehaves, start with the manual's
[troubleshooting](docs/manual.md#troubleshooting) table and the serial log. For
a systematic check use the [hardware checklist](docs/hardware-checklist.md).

---

<!-- o3chords: the nine notes -->
## One note of a chord

Every project at [o3chords.com](https://o3chords.com/) is a note, and three notes make a chord. o3Chords is the C of C major.

| Chord | | | |
|---|---|---|---|
| **C major** | **C** · **o3Chords**<br>a chord instrument you build | **E** · [rpi-audio](https://o3chords.com/rpi-audio/)<br>a USB audio box on a Raspberry Pi 5 | **G** · [zero-synth](https://o3chords.com/zero-synth/)<br>a synth on a Raspberry Pi Zero |
| **F major** | **F** · [track3r-os](https://o3chords.com/track3r-os/)<br>firmware for the Polyend Tracker | **A** · [o3-303](https://o3chords.com/o3-303/)<br>the Tracker as an acid bass machine | **C** · [o3-voc03er](https://o3chords.com/o3-voc03er/)<br>the Tracker as a vocoder |
| **G major** | **B** · [o3-sdk](https://o3chords.com/o3-sdk/)<br>the kit to write your own | **D** · [ScratchTJ](https://o3chords.com/scratchtj/)<br>a scratch deck you can print | **G** · [KuboShow](https://o3chords.com/kuboshow/)<br>live visuals and projection mapping |

## License

© 2026 no3z. o3Chords (firmware, documentation and enclosure design) is
licensed under
[Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International](https://creativecommons.org/licenses/by-nc-sa/4.0/)
(full text in [LICENSE](LICENSE)):

- **Attribution** — credit o3Chords / no3z and link to this licence.
- **NonCommercial** — no commercial use, including selling devices,
  kits or firmware built from this project.
- **ShareAlike** — if you share a modified version, it must use this same
  licence.

For commercial use, contact the author through GitHub.

The vendored TinyUSB (MIT) and esp_tinyusb (Apache-2.0) components in
`components/` keep their own licenses.
