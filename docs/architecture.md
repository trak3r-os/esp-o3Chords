# Architecture

How the firmware is put together: where input enters, which object owns which
state, how a chord becomes MIDI in time, and how settings are stored. For what
the instrument does see the [manual](manual.md); for every setting see the
[parameter reference](parameters.md).

- [Overview](#overview)
- [Main loop and timing](#main-loop-and-timing)
- [State ownership](#state-ownership)
- [Screen: UiModel and preview](#screen-uimodel-and-preview)
- [How a chord becomes notes](#how-a-chord-becomes-notes)
- [Live engine](#live-engine)
- [Joystick](#joystick)
- [MIDI](#midi)
- [Persistence](#persistence)
- [How to add things](#how-to-add-things)
- [Source map](#source-map)
- [Testing](#testing)

## Overview

```text
keypad · encoder · CON/BAK        joystick ADC
          │                            │
          ▼                            ▼
   production_ui                 input_joystick ── joy_live
   (navigation, keys, 0 layer)   (presets)         (Harp, Morph, Pulse, Solo)
          │                            │                     │
          └──────► commit_config() ◄───┘                     │
                        │                                    │
                        ▼                                    ▼
                     Config ──► Settings ──► Engine ◄── what the stick asks for
                        │                      │
              ┌─────────┤                      │ events with a deadline
              ▼         ▼                      ▼
          autosave   UiModel            MidiScheduler (esp_timer task)
              │         │                      │
              ▼         ▼                      ▼
             NVS    renderer ─► PanelSync   NoteLedger ─► Router ─► USB device
                                   │                             ├─► USB host
                                   ▼                             └─► BLE
                                 OLED
```

`main.cpp` sets up the hardware and runs the loop. The native tests call the
same functions and replace only the hardware behind them.

## Main loop and timing

One pass takes about 2 ms (`kPassMs`). Everything slower has its own interval:

| Work | How often |
|------|-----------|
| Keypad, encoder, buttons | Every pass. A key counts after 4 ms, its release after 25 ms |
| Joystick | Every 10 ms (`kJoystickMs`), evenly spaced, because filter and gestures count samples |
| Engine, live presets, transports, autosave check | Every pass |
| Drawing a frame | Every 55 ms on the Play screen and the calibration page, or when something changed; otherwise once a second |
| Sending a frame | One slice of 40 bytes on the wire (`kSliceBytes`) per pass |

Two rules follow from this.

**The loop never produces a deadline.** It may be late: a flash write, a display
fault or a long pass all happen. The engine therefore plans 150 ms ahead
(`kLookaheadMs`) and gives every event its time. `MidiScheduler` sends it from
the esp_timer task. An attack that is more than 60 ms late (`kLateMs`) is
dropped, not played in a burst.

**The display never holds up the music.** The panel hangs on a 100 kHz I²C bus,
where a full frame takes about a tenth of a second. `PanelSync`
(`oled_panel_sync`) keeps a copy of what the panel shows and returns only the
bytes that differ, in slices. With some frames it also resends one unchanged
page, which repairs noise on the bus. After a refused transfer the driver waits
50 to 500 ms; after eight in a row the bus is set up again. A missing display is
looked for every five seconds. The instrument plays without one.

## State ownership

| Object | Owns |
|--------|------|
| `contract::Config` (`AppState::config()`) | Every saved setting. Validated, with a revision |
| `Settings` | The flat projection of Config that the engine reads. `AppState::sanitize()` clamps every field |
| `UiState` | Navigation: mode, cursors, confirmation, 0 layer, tap tempo |
| `UiNavState` | What input and screen share: held degree, dirty flags, pop-up text |
| `ChordModifier` | Live state of the chords: octave shift, manual inversion, armed or morphed quality |
| `JoystickState` | The stick: directions, motion, latches, strings, sounding notes |
| `Engine` | Held chord, arpeggio, pulse and solo, each with a plan of what is still to sound |
| `NoteLedger` | Who holds which sounding note. Shared by the scheduler task and the main loop, locks itself |

**`commit_config()` is the only way to change a setting.** It lives in
`input_context.cpp`. It validates the edited Config, ends what the change makes
invalid, projects the result onto `Settings`, engine and transports, rebuilds
the seven chords when the scale changed, and marks the Config for saving. A
value written straight into `Settings` is lost at the next commit.

`Config.key` and `Config.scale` are indexes; `config::sync_names()` derives the
names. A style scale has up to three meanings, all in `types.h` and `joy_live`:

| Scale | Used for | Style scales |
|-------|----------|--------------|
| `Settings::scale` | The engine: degrees and chords | Major for all fifteen |
| `live::melody_scale()` | Lines: Lead, Bass, Harp, Solo | Major, except Blues (Minor Blues), Funk (Mixolydian), Trap (Natural Minor) and Flamenco (Harmonic Minor) |
| `live::harmony_scale()` | What Morph and Discover make of a chord | The melody scale, but Mixolydian for Blues |

## Screen: UiModel and preview

The renderer reads plain data and never touches the engine:

| Data | Made by | Contains |
|------|---------|----------|
| `contract::UiModel` | `prod::model_snapshot()`, on top of `ui_model::project()` | Config, navigation, menu rows, chord names, sounding notes, tempo and beat, links, pop-up |
| `app::JoystickPreview` | `app::joystick_preview()` | What each direction would do, plus strings, morph result, pulse tick and solo trail |
| `ui::StickView` | `stick_view()` in `production_render.cpp` | Position of the stick, latches, armed chord, "release the stick" |

`joystick_preview()` uses the same functions as the gesture handlers
(`notes_for_source()`, `morph_quality()`, `harp_strings()`), so that the dial
and the sound come from one place.

`production_render.cpp` picks the screen. The chord side of Play shows the map
of the keys again when nothing has sounded for five seconds (`kRestingMs`).
`joystick_screens.cpp` has one drawing
function per kind of preset. `widgets.cpp` holds the shared parts: header, bars,
lists, chips, dial, piano and chord symbols.

Text has four sizes: `kTiny` (5 pixels, capitals only), `kBody` (5×7),
`kTitle` (14 pixels) and `kHero` (21 pixels). The spacing is proportional and
positions are in pixels. A row of `kBody` holds 21 characters in the worst case,
so labels and hints are written to that limit. `text_fit()` shortens what does
not fit. A filled bar or chip always means "the encoder holds this" or "this is
in force".

## How a chord becomes notes

`Engine::voice_chord()` is the single path: **register** (the octave, never
overridden) → **inversion** → **voicing spread**. A manual inversion (keys 8
and 9) wins. Otherwise voice leading picks it:

- **Off**: as written.
- **Smooth**: the inversion and placement nearest the previous chord.
- **Common**: the same, but notes shared with the previous chord stay first.

Candidates have their bass within ±6 semitones of the tonic at the selected
octave, so a progression cannot drift.

A morph is another shape of the chord already struck. It is always voiced from
the chord as the key played it, not from the morph before it. A direction
therefore gives the same notes every time, and going back is exact.

## Live engine

`engine_live.cpp` holds what the joystick does to the music; `engine.cpp` the
rest. `src/engine/engine.h` states the behaviour of each call.

| Call | Does |
|------|------|
| `trigger_step()` / `release_held()` | A chord key goes down / up |
| `morph_held()` | Re-voices the held chord after a change of `modifier()`. Shared notes ring on |
| `pluck()` | One note that ends by itself, optionally delayed (Harp) |
| `pulse_start()` / `pulse_stop()` | Strikes a chord in a rhythm from `pulse_player` |
| `solo_update()` | Feeds the improviser, `SoloPlayer`, on every pass |

**A key is always answered.** `sound_held()` sounds the first note, or the first
strum, at the press. The rest follows on the beat, and waits when there is no
clock. (Salsa and Reggae begin with a rest, which they keep while a clock runs.)
A one-shot of an arpeggio or strum rhythm plays one round of the pattern,
at most a bar. The accent belongs to the beats of the timeline, not to the first
note of a pattern.

**One timeline.** `MidiClock::timeline()` gives the position of the beat in wall
clock time, for the internal clock and for an outside one. Every deadline is
computed from it, so nothing drifts and nobody counts ticks for himself. Its
`epoch` changes when tick numbers start over (Start, a new master, a lost clock,
a silent master that goes on). The engine then takes back its plans and falls in
with the new beat. For
an outside clock the tempo and the beat come from a straight line through the
last two beats of arrivals, because BLE delivers ticks in bundles.

**Plans can be taken back.** Arpeggio, strum rhythm, pulse and solo each keep a
list of planned attacks. Every attack is a *strike*: one id for its note-ons and
its own note-offs. `cancel_unstarted()` removes the strikes that have not begun.
Each planned solo step stores a copy of the `SoloPlayer` from before it, so
after a change of chord the line continues from the last note that was heard.

**Sources.** Each producer has a source id: chord 1, lead 2, pluck 3, solo 4;
latched joystick notes have their own. The ledger releases a pitch only when no
source holds it any more.

**The improviser is pure.** `SoloPlayer` knows nothing about MIDI, clocks or
tasks. It gets the harmony as pitch classes and the stick as numbers, and
returns one step at a time. The same seed and input give the same line, which is
what its tests rely on.

## Joystick

`Config.active_preset` selects one of twelve presets (`app::PresetId`). Each
belongs to a family (`app::JoyFamily`) with its own parameter set in
`JoyFamilyState`:

| Family | Presets | Behaviour |
|--------|---------|-----------|
| NOTES | Lead, Harp, Bass, Drone | Plays notes from a source: walk, clock or strings |
| CHORD | Morph, Pulse, Colors, Discover, Voicings | Morph and Pulse act on the current chord. Voicings is a setting, so it changes a held chord too. Colors and Discover arm the next chord and make no sound |
| SOLO | Solo | Steers the improviser |
| CONT | Bend, Macro | Sends pitch bend, vibrato, controllers or aftertouch from the position |
| PARAM | None | Edits settings from the stick. Code and wire format exist, no preset uses it |

`recall_preset()` overwrites the parameters of a preset's own family with its
factory values every time a different preset is chosen. Solo has a family of its
own, so its values stay.

**Edges and levels.** The note and colour presets react to a change of
direction. Morph, Pulse and Solo do not: `live::service()` compares on every
pass what stick and latch ask for with what is running, and tells the engine
only the difference. A missed edge can therefore not leave anything on.
`live::before_chord()` runs before a chord key strikes, so that a morph in force
is already the right one for the new chord.

**Units.** The driver returns ADC units around the measured centre.
`JoystickAnalog::normalize_axis()` is the only conversion to the ±512 that the
app layer uses. A direction engages at 1200 units and lets go at 80 % of that; a
change to a neighbouring direction has to last 25 ms.

**No stick button.** `kJoyPinSw` in `pins.h` is not wired and never read.

## MIDI

- **`Router`** sends every message to all registered `TransportSink`s: BLE, USB
  device and USB host. Its methods are not virtual; a new transport subclasses
  the sink.
- **`RecoveringSink`** is the base of the three. When a link refuses data, lost
  note-ons are dropped. Note-offs, bends and controllers are kept, the latest
  value of each, and sent when the link takes data again. With more than 24
  waiting, or after the link was gone, it silences all sixteen channels
  instead.
- **`midi_wire`** has the pure parsers: clock and transport bytes from USB
  packets and from BLE packets, and the search for the MIDI port in a USB
  descriptor.
- **`MidiThru`** passes on notes, bends and controllers from an instrument on
  the USB host port to the other transports, and releases what it left sounding
  when it is unplugged.
- **Clock input** may come from any task: `MidiClock::feed_byte()` uses atomics
  only. The first transport that sends clock owns it until it falls silent for
  two seconds.
- **Bend range** (RPN 0) is sent when a link comes up and when the setting
  changes.

The USB role is applied once at boot. The setting is only a wish until then; the
System menu shows "Restart needed" while the two differ.

## Persistence

**When.** `app::Autosave` decides. A flash write stops both cores for
milliseconds, so it waits until one second after the last edit *and* until
nothing has sounded for 400 ms. After 30 more seconds it writes anyway. A failed
write is tried again after a growing pause of up to a minute; from the third
failure on the player is told. Restart and Update firmware save first.

**What.** `config_codec.cpp` writes 128 bytes, version 5, into NVS (namespace
`chord_esp`, key `settings_v2`):

| Bytes | Content |
|-------|---------|
| 0 – 7 | Magic `0x4F334346`, version, size |
| 8 – 80 | Common fields |
| 81 – 82 | Roll and its direction |
| 83 – 118 | NOTES, CHORD, CONT and PARAM parameters |
| 119 – 122 | SOLO parameters |
| 123 | Preset in the low seven bits, Morph/Pulse latch in the top bit |
| 124 – 127 | CRC-32 |

**Older versions** are read and converted straight to the current Config, not
step by step:

| Version | Function | Notes |
|---------|----------|-------|
| 1 | `migrate_v1_result()` | The raw `Settings` struct, 112 bytes, under the old key `settings` |
| 2 | `migrate_v2()` | 96 bytes. The old recipes become presets |
| 3 | `migrate_v3()` | 128 bytes, with preset numbers of its own |
| 4 | `migrate_v4()` | 124 bytes. Presets were renumbered in version 5 |

Each migration keeps a frozen copy of its old numbering and never uses today's
enum. Data that is damaged or from a newer version is never overwritten without
asking: the device runs on factory settings, saving is blocked, and System →
Restore defaults lifts the block.

The stick's centre is stored separately (`joy_cal`) and survives Restore
defaults.

## How to add things

### A preset

1. Add a value to `PresetId` and an entry to `kPresets`, with a hint of at most
   21 characters (`joy_family.h`, `joy_family.cpp`).
2. Give it factory values in `preset_defaults()`, and a second value in
   `joystick_push_param()` if it has one.
3. Add the behaviour to its family's handler in `input_joystick.cpp`, or to
   `joy_live.cpp` if it acts on a running chord.
4. Fill in `joystick_preview()` and add a drawing to `draw_joystick_screen()`.
5. Decide which rows it shows: `joystick_row_applies()` in `parameters.cpp`.
6. The stored number is the enum value. A preset added at the end needs no
   migration. One inserted in the middle needs a new wire version and a frozen
   table for the old one.
7. The 0 layer has twelve cells and all are taken. `preset_for_key()` and the
   names in `draw_preset_layer()` need a new idea for the thirteenth.
8. Add scenarios to `test/tools/screens.h` and a section to
   `joystick-modes.md`.

### A pulse rhythm

Change a line of `kPatterns` in `pulse_player.cpp`: name (six characters at
most), length and gate in ticks (24 to a quarter note), and up to 16 hits with
their loudness in percent. There is one rhythm per direction, so a new one
replaces an old one. Lengths count from tick 0 of the clock, which keeps every
rhythm on the beat. The dial and the bar at the bottom draw themselves from the
table.

### A solo style

1. Add it to `SoloStyle`, before `kCount` (`joy_family.h`).
2. Add a row to `kTaste` (what the style likes: leaps, tension, chromatic notes,
   length of notes) and four grooves to `kGroove` in `solo_player.cpp`.
   `compose_phrase()` decides how bars repeat and answer each other.
3. Add the name in `solo_style_name()` (`parameters.cpp`) and `kStyles`
   (`joy_live.cpp`), and raise the maximum of the `SoloStyle` row in
   `kDescriptors`.
4. Extend `test_solo_player`, which checks every style against the harmony.

### A setting

Add a `ParamId`, a line in `kDescriptors`, its cases in `read()`, `mutate()` and
`format()`, a check in `contract::validate()`, a place in the wire format, and
the projection in `settings_bridge.cpp`. If it is sometimes without effect, add
it to `applies()`.

## Source map

| Path | Responsibility |
|------|----------------|
| `src/main.cpp` | Setup and main loop |
| `src/app/contracts/contracts.h` | Config, ParamId and UI contracts |
| `src/app/input_context.*` | `InputContext`, the bundle of references that handlers get, and `commit_config()` |
| `src/app/production_ui.*` | Keys, encoder, menus, 0 layer, pop-ups, `model_snapshot()` |
| `src/app/input_joystick.*` | Presets that play notes, arm chords or send controllers; the preview |
| `src/app/joy_live.*` | Harp, Morph, Pulse and Solo |
| `src/app/morph.*` | What each direction makes of a chord; `quality_tension()`, the order of Discover |
| `src/app/joy_family.*` | Families, presets and their factory values |
| `src/app/parameters.*` | Menu rows: order, range, visibility, text |
| `src/app/config_codec.*` | Wire format, migrations, factory settings |
| `src/app/settings_bridge.*` | Config → Settings → engine |
| `src/app/autosave.h` | When to write to flash |
| `src/engine/engine.*`, `engine_live.cpp` | Chords, arpeggio, strum; morph, pluck, pulse, solo |
| `src/engine/solo_player.*`, `pulse_player.*` | The improviser and the rhythms |
| `src/engine/midi_clock.*`, `midi_scheduler.*`, `note_ledger.*` | Time, delivery, ownership of notes |
| `src/midi/` | Router, transports, recovery, parsers, thru |
| `src/ui/` | Renderer, joystick screens, widgets, names |
| `src/drivers/` | I²C, OLED and `oled_panel_sync`, keypad, joystick, encoder, buttons, NVS |

## Testing

```bash
./test/run_tests.sh          # configure, build and run every suite
pio run -e esp32s3           # firmware build
```

Both run in CI on every push.

- **`test/tools/device.h`** is a whole simulated instrument (`screens::Rig`):
  keys, stick, clock, engine and screen. Every scenario in
  `test/tools/screens.h` is played on it.
- **Golden framebuffers** in `test/golden/` pin those screens pixel by pixel.
- **`test_session_fuzz`** plays random sessions with keys, stick, menus and
  clock, and checks what must always hold, such as no hanging notes.
  `O3_FUZZ_SESSIONS=5000` makes the run longer, `O3_FUZZ_SEED=…` starts at a
  given one.

What the host tests cover, and what they cannot:

| Covered on the host | Only on the device |
|---------------------|--------------------|
| Engine, clock, scheduler and ledger with simulated time | Real timing under load, sound in a real synthesizer |
| Presets, with a simulated stick and the driver's thresholds | How the stick feels, noise of the ADC |
| Navigation, menus, every screen in pixels | The OLED panel itself |
| Config, migrations and storage logic with an NVS stand-in | A save and reload in real flash |
| Display transfer, keypad, encoder and joystick drivers against simulated GPIO, ADC and I²C | The wiring and the I²C bus |
| Parsers, recovery and thru | USB enumeration, host mode, BLE pairing and throughput |

For the right column there is the [hardware checklist](hardware-checklist.md):
the steps for the first flash of a new firmware, with what to expect.
