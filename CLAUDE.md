# o3Chords — Claude Code Project Guide

## What this project is

ESP32-S3 USB/BLE MIDI chord instrument. A 4×4 keypad triggers diatonic chord
degrees. A joystick (twelve presets) changes the sounding chord, strikes it in
a rhythm, improvises over it, plays notes or sends continuous control. A rotary
encoder and a 128×64 OLED edit the settings. Output is standard MIDI — USB and
BLE simultaneously via a fan-out router.

User docs: `docs/manual.md`, `docs/joystick-modes.md`, `docs/parameters.md`.
Developer overview: `docs/architecture.md`. First flash:
`docs/hardware-checklist.md`. Docs and code comments are in English.

## Build

```bash
pio run -e esp32s3                  # firmware (platform pinned: espressif32@6.13.0, ESP-IDF 5.5.3)
pio run -e esp32s3 -t upload        # flash
pio device monitor -b 115200        # serial log
pio run -e esp32s3_keypadtest -t upload   # keypad wiring test, no app logic
```

The 8 MB-board / 2 MB-sdkconfig flash size warning is expected.

## Native test suite (no hardware needed)

```bash
./test/run_tests.sh                 # configure + build + run all suites (test/build)
cmake -B test/build -S test && cmake --build test/build -j
ctest --test-dir test/build --output-on-failure
```

CI: `.github/workflows/tests.yml` (native suite) and `firmware.yml`
(PlatformIO build) on every push.

`test/build/screen_dump` renders the real OLED screens on the host:
`./screen_dump` lists scenarios, `./screen_dump <name>` prints the pixels,
`--calls` lists the draw calls instead, `--raw` prints one character per pixel,
and `./screen_dump --voicing` prints the notes a few progressions sound in each
voice-leading mode. `python3 test/tools/contact_sheet.py out.png` lays every
screen out on one picture. Scenarios live in `test/tools/screens.h` and are
played on `test/tools/device.h`, a simulated instrument.

Golden framebuffers in `test/golden/` pin the screens; regenerate with
`UPDATE_GOLDEN=1` only after looking at the screen, then refresh the doc
screenshots with `python3 test/tools/golden_to_png.py`.

## Architecture

```
main.cpp             — setup and a 2 ms loop
├── Drivers  (keypad, joystick, encoder, buttons, OLED + PanelSync, I2C, NVS)
├── Engine
│   ├── engine / engine_live — chords, arp, strum / morph, pluck, pulse, solo
│   ├── SoloPlayer, pulse_player — improviser and rhythms, no MIDI or clock inside
│   ├── MidiClock      — internal/external clock, timeline()
│   ├── MidiScheduler  — timed event queue on the esp_timer task
│   ├── NoteLedger     — which source holds which sounding note
│   └── ChordModifier  — live octave / inversion / quality / voice-leading memory
├── MIDI     (Router → BLE, USB device, USB host, each a RecoveringSink;
│             midi_wire parsers; MidiThru)
├── App
│   ├── production_ui  — navigation, keypad, 0 layer, tap tempo, model_snapshot()
│   ├── input_joystick — note, colour and controller presets, joystick_preview()
│   ├── joy_live       — Harp, Morph, Pulse, Solo; morph — the chord per direction
│   ├── joy_family     — five families, twelve presets and their factory values
│   ├── parameters     — menu rows: order, range, visibility
│   ├── config_codec   — Config wire format v5, migrations, factory defaults
│   └── autosave       — when to write to flash
└── UI       (production_render, joystick_screens, widgets, display_names)
```

## Key design rules

- **Config is the authority, and `commit_config()` is the only way in.**
  `app::commit_config()` (input_context.cpp) validates an edited
  `contract::Config`, projects it onto `Settings`/engine/transports, rebuilds
  the progression when the scale changed and marks it for autosave. Encoder
  edits, key changes, Reset and the joystick's own setting changes (walk
  velocity, Voicings) all go through it. Never write a persisted value to
  `Settings` directly — the next commit overwrites it from Config.
  `Config.key`/`Config.scale` are indexes; the name strings are derived
  (`config::sync_names`). `Settings::scale` holds the *engine* scale, which is
  "Major" for every genre mode. Lines use `live::melody_scale()`, Morph and
  Discover `live::harmony_scale()`: Blues, Funk, Trap and Flamenco differ.
- **Settings** is a flat POD struct; `AppState::sanitize()` clamps every
  field.
- **Stored format**: 128 bytes, version 5, magic 0x4F334346. Versions 1–4
  migrate straight to the current Config, each with a frozen copy of its old
  preset numbering; keep them working when changing the format. Saving waits
  for 1 s without edits and 400 ms of silence (at most 30 s more), because a
  flash write stops both cores.
- **How a chord becomes notes** is one function, `Engine::voice_chord()`:
  register (Octave, never overridden) → inversion → voicing spread. The
  inversion is the player's when one is set by hand (keys 8/9,
  `ChordModifier::set_manual_inversion`), otherwise voice leading's: Off =
  as written, Smooth = the inversion/octave placement nearest the previous
  chord, Common = same but shared notes stay put first. Candidates are
  limited to a bass within ±6 semitones of the key's tonic at the selected
  octave, so progressions cannot drift.
- **The main loop never produces a deadline.** The engine plans 150 ms ahead,
  computes every time from `MidiClock::timeline()`, and hands events to
  `MidiScheduler`. Never count ticks or time notes in the loop. Only the answer
  to a key (`sound_held()`: first note or strum) sounds at once, clock or not. When the
  timeline's `epoch` changes, plans are taken back and made again.
- **Every planned attack is a strike**: one id for its note-ons and its own
  note-offs. Cancel with `cancel_unstarted()`, which leaves begun strikes alone.
- **Morph, Pulse and Solo are level-triggered.** `app::live::service()` compares
  what the stick asks for with what runs, on every pass. Do not add edge
  handlers for them. A morph is voiced from the chord as struck, never from the
  previous morph.
- **Two tasks**: `MidiScheduler` fires from the esp_timer task, everything else
  runs in the main loop. The scheduler and `NoteLedger` are shared and lock
  internally.
- **Router** fans out to all registered `TransportSink`s synchronously.
  Non-virtual methods — subclass via TransportSink, not Router.
- **UI navigation** (production_ui): Play → Select (`#`) → Edit. In Play the
  encoder edits the value under the PLAY cursor (`play_cursor` /
  `joystick_cursor`); long `#` opens System; holding `0` shows the twelve
  presets, tapping it sets the tempo. Chord keys play in the menus too.
- **The renderer draws plain data** (`UiModel`, `JoystickPreview`,
  `StickView`), never the engine. The preview uses the same functions as the
  gesture handlers.
- **Screen text**: 21 characters per row in `kBody` (5×7). `kTiny` is 5 px
  capitals, `kTitle` 14 px, `kHero` 21 px. Menu rows are 122 px wide. A filled
  bar or chip means "the encoder holds this" or "this is in force".
- **Joystick axes are ±512 in the app layer.** The driver reports ADC units;
  `JoystickAnalog::normalize_axis()` is the single conversion
  (`process_joystick()` stores the result in `js.raw_x/raw_y`).

## Test suite structure

One suite per file in `test/unit/`, registered in `test/CMakeLists.txt`;
currently 52 suites, ~1,000 tests, all green. Start here:

- Chords and time: `test_chord_building`, `test_engine_live` (morph, pulse,
  solo, plans), `test_solo_player`, `test_midi_scheduler`,
  `test_midi_clock_external`, `test_note_ledger`.
- Joystick: `test_joy_live`, `test_morph`, `test_joystick_feel`,
  `test_joystick_presets`, `test_joy_presets`.
- Whole instrument: `test_session_fuzz` plays random sessions and looks for
  hanging notes (`O3_FUZZ_SESSIONS`, `O3_FUZZ_SEED`).
- App and UI: `test_parameters`, `test_config_codec`, `test_navigation`,
  `test_autosave`. Golden framebuffers: `test_ui_snapshot` (every scenario of
  `screens.h`), `test_production_ui`.
- Real drivers against simulated hardware (`test/stubs_hw/`):
  `test_oled_transfer`, `test_input_drivers`. MIDI wire format and link
  recovery: `test_midi_transport`. NVS stand-in: `test_storage`.

## Known gaps

- Every setting, Key included, changes on each encoder tick; there is no
  apply-on-release.
- Octave and inversion are live `ChordModifier` state without a `ParamId`, so
  the PLAY cursor and the saved Config leave them out on purpose.
- Voice leading Common rarely differs audibly from Smooth on triads (the
  nearest placement already keeps the shared notes); it mainly matters for
  four-note-and-larger chords.
- The `JoystickPlayMode` compatibility helpers in input_context.cpp
  (`apply_joystick_mode`, `cycle_joystick_mode_in_filter`,
  `joy_cycle_mode_config`) and `Engine::play_notes`/`play_chord` have no
  production callers; only tests drive them.
- `joystick_rotation` rotates directions and X/Y in opposite senses for odd
  values; it has no UI row and is only reachable from a migrated v1 blob.
- `recall_preset()` reloads a preset's factory values whenever another preset is
  chosen; tuning within a family is not kept per preset. Solo, alone in its
  family, keeps its own.
- Song Position Pointer is ignored: after Continue the beat goes on from where
  it was, not from where the DAW is.
- The Salsa and Reggae strum rhythms start with a rest.
- Repeat with plain chords runs on Duration, not on the clock.
- `main.cpp` sets `col_offset = 2` for an SH1106 panel; an SSD1306/SSD1315
  needs 0.
- The native suite cannot see timing, key debounce, USB and BLE, OLED
  legibility, the feel of the stick or saving to real flash. After a change to
  any of them, work through `docs/hardware-checklist.md` on a board.
