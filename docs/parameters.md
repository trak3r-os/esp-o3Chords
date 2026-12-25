# Parameter Reference

Every row of the three menus, in the order in which it appears. For how to move
through the menus see the [manual](manual.md#menus).

- [Chords menu](#chords-menu)
- [Joystick menu](#joystick-menu)
- [System menu](#system-menu)
- [Values without a row](#values-without-a-row)
- [For developers](#for-developers)

A row that would do nothing with the current settings is hidden; the column
**Shown** says when it appears. Where that column is empty, the row is always
there. Every change is heard at once and saved by itself.

## Chords menu

Tap **#** on the chord side of the Play screen.

| Row | Range | Factory | Shown | What it does |
|-----|-------|---------|-------|--------------|
| **Key** | C – B | C | | The key of the chords. Also on keys A and B |
| **Scale** | 22 names | Major | | Which seven chords are on the keys. See [Scales](#scales) |
| **Style** | Chord, Strum, Arp | Chord | | All notes together, one after another, or one at a time in tempo |
| **Arp rate** | Quarter, Eighth, Sixteenth, Triplet | Eighth | Style Arp | The note value of the arpeggio |
| **Arp pattern** | Up, Down, Up-Down, Down-Up, Up & Down, Random, As played | Up | Style Arp | The order of the notes. Up-Down plays the outer notes once, Up & Down twice. As played gives the same order as Up |
| **Arp octaves** | 1 – 4 | 1 | Style Arp | How many octaves the arpeggio covers |
| **Arp gate** | 5 – 100 % | 80 % | Style Arp | How long each note sounds, as part of its step |
| **Strum time** | 0 – 60 ms | 14 ms | Style Strum | Time from one note of the strum to the next. Roll replaces it when it is not 0 |
| **Strum rhythm** | Off, Salsa, Bossa, Reggae, Funk | Off | Style Strum | Strums a repeating pattern while the key is held. With Trigger on Shot, one bar of it. Salsa and Reggae begin with a rest of an eighth note |
| **Trigger** | Shot, Hold, Repeat | Hold | | Shot: sounds for Duration. Hold: sounds while the key is down. Repeat: struck again every Duration. For arpeggios and strum rhythms see below |
| **Duration** | 20 – 4000 ms | 240 ms | Style Chord or Strum with Trigger Shot or Repeat, or a strum rhythm | Length of a chord, and the time between repeats |
| **Velocity** | 1 – 127 | 90 | | Loudness of the chords |
| **Voicing** | Close, Default, Drop2, Drop3, Open, Shell, Rootless, Guitar | Default | | How the notes are spread. Explained under [Voicings](joystick-modes.md#voicings) |
| **Voice leading** | Off, Smooth, Common | Smooth | | Chooses inversions so that the notes move little. See the [manual](manual.md#octave-inversion-and-voice-leading) |
| **Roll** | 0 – 60 ms | 0 ms | Style Chord or Strum | Time between the notes of a chord, like a rolled piano chord |
| **Roll direction** | Up, Down, Out, In | Up | Roll above 0, Style Chord or Strum | From the bottom, from the top, from the middle out, or from the outside in |
| **Swing** | 0 – 100 % | 0 % | | Delays every second eighth or sixteenth of arpeggios and of Solo. 67 % is triplet swing. In a strum or a roll it delays every second note |
| **Humanize** | 0 – 40 ms | 6 ms | | Small random timing differences between the notes of a chord or an arpeggio. The beat itself stays steady |
| **Accent** | Off, Downbeat, Backbeat, Every 4th | Off | Style Arp, or a strum rhythm | Plays some beats of the bar louder: the first; the second and fourth; or every fourth note or strum. The bar begins with the key. In a strum rhythm the strongest strum of the beat takes the accent |
| **Vel. random** | 0 – 30 | 0 | | Random loudness differences between the notes of a chord or an arpeggio |
| **Tempo** | 20 – 300 BPM | 120 | | The device's own tempo. Not used while an outside clock leads |

An arpeggio or a strum rhythm plays one round with Shot: every note of the
pattern once, or one bar if that is shorter. With Repeat it goes round on the
beat while the key is down, as it does with Hold.

### Scales

The first seven are modes. Key 1 is the first degree, key 7 the seventh. The
examples are in C.

| Scale | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|
| Major | C | Dm | Em | F | G | Am | Bdim |
| Natural Minor | Cm | Ddim | D# | Fm | Gm | G# | A# |
| Harmonic Minor | Cm | Ddim | D#aug | Fm | G | G# | Bdim |
| Dorian | Cm | Dm | D# | F | Gm | Adim | A# |
| Mixolydian | C | Dm | Edim | F | Gm | Am | A# |
| Sus2 | Csus2 | Dsus2 | Esus2 | Fsus2 | Gsus2 | Asus2 | Bsus2 |
| Sevenths | Cmaj7 | Dm7 | Em7 | Fmaj7 | G7 | Am7 | Bm7b5 |

The other fifteen are styles. The keys follow a progression of that style, so
the numbers are not degrees.

| Scale | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|
| Salsa | Cmaj7 | F7 | G7 | Am7 | Dm7 | E7 | Bmaj7 |
| Bossa Nova | Cmaj7 | Dm7 | G7 | Emaj7 | Fmaj7 | Am7 | Bmaj7 |
| Bachata | C | Am | Dm | G7 | E | F | B7 |
| Reggaeton | Am | F | C | G | Dm | E | B7 |
| Jazz | Dm7 | G7 | Cmaj7 | Am7 | Em7 | F7 | Bmaj9 |
| Neo Soul | Cmaj9 | Fmaj7 | Dm9 | G7 | Em7 | Am7 | Bm7 |
| Gospel | Cmaj7 | D7 | Fmaj7 | Em7 | Gmaj7 | Am7 | B7 |
| Lofi | Dm9 | G7 | Cmaj7 | Am7 | Em9 | Fm7 | Bmaj7 |
| Blues | C7 | D7 | F7 | E7 | G7 | A7 | B7 |
| Funk | C7 | F7 | D7 | A#7 | E7 | G7 | A7 |
| R&B | Cmaj7 | Em7 | Am7 | Fmaj7 | Dm9 | G7 | Bmaj7 |
| Pop | C | G | Am | F | D | E | B |
| Trap | Cm | G# | A# | Dm | Fm | B | C# |
| Motown | C | F | Am | G | D | Em7 | B7 |
| Flamenco | Cm | A# | G# | G7 | Dm | B | E7 |

Under these fifteen, everything that needs a scale (Lead, Bass, Harp, Solo,
Morph, Discover) uses the major scale of the key, with four exceptions:

| Style | Scale of the melodies |
|---|---|
| Blues | Blues scale: C D# F F# G A#. Morph and Discover use Mixolydian |
| Funk | Mixolydian |
| Trap | Natural minor |
| Flamenco | Harmonic minor |

## Joystick menu

Tap **#** on the joystick side. The first row is always **Preset**; the others
depend on it. What each preset does is in the
[joystick reference](joystick-modes.md).

| Row | Range | Shown for | What it does |
|-----|-------|-----------|--------------|
| **Preset** | Twelve names | All | Chooses the preset and loads its factory values (Solo keeps yours). A new device starts on Solo |
| **Style** | Melodic, Blues, Bebop, Flow | Solo | How it improvises |
| **Speed** | Stick, Quarter, Eighth, Triplet, Sixteenth | Solo | The note value, or let the stick choose |
| **Octave** | -2 – +2 | Solo | Moves the middle of the melody |
| **Runs** | While pushed, Latched | Solo | Latched: goes on without the stick until a quick flick |
| **On release** | Return, Keep | Morph, Pulse | Keep is the same as "Latch on" on the Play screen |
| **Source** | Degrees, Scale, Chord tones, Intervals, Pentatonic | Lead, Harp, Bass, Drone | Which notes are on the stick |
| **Gesture** | Clock, Walk, Sweep | Lead, Harp, Bass, Drone | Eight directions, steps up and down, or strings |
| **Voices** | Note, Chord | As Source, except with Sweep | One note or a chord per direction |
| **Sustain** | Momentary, Latch | As Source, except with Sweep | Sound while pushed, or until pushed again |
| **Mono** | Off, On | As Source, except with Sweep | On: a new note ends the previous one |
| **Octave** | -2 – +2 | Lead, Harp, Bass, Drone | Moves the notes |
| **Vel mode** | Fixed, Distance | Lead, Harp, Bass, Drone | Fixed: always Velocity. Distance: how hard you push, or how fast you sweep |
| **Channel** | Chord, Lead | Lead, Harp, Bass, Drone | Lead means the Joy channel, Chord the Chord channel |
| **Note length** | 20 – 4000 ms | Gesture Sweep, or Sustain Momentary while Trigger is not Hold | How long a note sounds. Harp strings ring four times as long |
| **Palette** | Thirteen names | Colors, Discover | The set of eight chord types. See the [list](joystick-modes.md#colors) |
| **X target**, **Y target** | Bend, Vibrato, CC, Aftertouch | Bend, Macro | What each axis sends |
| **X CC**, **Y CC** | 0 – 127 | Bend, Macro, when that target is CC | The controller number |
| **Bend snap** | Chord tones, Chromatic, Off | Bend, Macro, when a target is Bend | Which pitches the bend stops at |
| **Bend range** | ±2, ±5, ±7, ±12 semitones | Bend, Macro, when a target is Bend or Vibrato | Bend at full push. Also sent to the synthesizer |
| **Curve** | Linear, Exp, Log | Bend, Macro | How the values follow the stick. Exp makes small movements finer, Log makes them stronger |
| **Deadzone** | 0 – 90 % | Bend, Macro | The part of the way in which nothing happens |
| **Velocity** | 1 – 127 | Solo, Lead, Harp, Bass, Drone | Loudness. 100 leaves a push as it is |
| **Joy channel** | 1 – 16 | Solo; Bend and Macro when a target is CC or Aftertouch; the others when Channel is Lead | MIDI channel of the joystick. Bend and Vibrato use the Chord channel instead |

### Factory values per preset

| | Lead | Harp | Bass | Drone |
|---|---|---|---|---|
| Source | Scale | Chord tones | Scale | Degrees |
| Gesture | Walk | Sweep | Clock | Clock |
| Voices | Note | – | Note | Chord |
| Sustain | Momentary | – | Momentary | Latch |
| Mono | Off | – | On | Off |
| Octave | +1 | 0 | -2 | 0 |
| Vel mode | Distance | Distance | Fixed | Fixed |
| Channel | Lead | Lead | Chord | Chord |

| Preset | Factory values |
|---|---|
| Solo | Melodic, Speed Stick, Octave 0, While pushed |
| Morph, Pulse | Return |
| Colors | Palette Classic |
| Discover | Palette Sevenths |
| Bend | X Bend, Y Vibrato, Snap Chord tones, Curve Linear, Deadzone 10 % |
| Macro | X CC 1, Y CC 11, Curve Linear, Deadzone 10 % |

Choosing a preset loads these values again, except for Solo, which keeps the
ones you set until **Restore defaults**. Four rows are shared by all presets
and are not touched: **Velocity** (100), **Note length** (240 ms), **Bend
range** (±12) and **Joy channel** (1).

## System menu

Hold **#**.

| Row | Range | Factory | What it does |
|-----|-------|---------|--------------|
| **Chord channel** | 1 – 16 | 1 | MIDI channel of the chords |
| **Keys as stick** | Off, On | Off | Keys 1 to 9 act as [joystick directions](manual.md#keys-as-stick) |
| **Clock** | Internal, Auto, External | Auto | Where the tempo comes from. See [Clock](manual.md#clock-and-tempo) |
| **USB** | Off, Device, Host | Device | What the USB port does. Takes effect after a restart |
| **Bluetooth** | Off, On | On | Bluetooth MIDI. Takes effect at once |
| **Stick X**, **Stick Y** | Normal, Inverted | Normal | Swaps left and right, or up and down |
| **Stop all notes** | Action, asks first | | Silences everything. The same as holding **\*** |
| **Restore defaults** | Action, asks first | | All settings back to the factory values. The stick calibration stays |
| **Restart** | Action, asks first | | Saves, then restarts |
| **Update firmware** | Action, asks first | | Saves, then restarts in USB download mode |
| **About** | Action | | Version and credits, two pages |
| **Calibrate stick** | Action | | [Measures the centre](manual.md#calibrating-the-stick) of the joystick |

The USB and Bluetooth rows also show the state of the connection: linked,
waiting or retrying. The top line shows "Restart needed" after a change of USB,
and "Not saved" when settings cannot be stored.

## Values without a row

| Value | Where it is set | Saved |
|-------|-----------------|-------|
| Octave, -3 to +3 | Keys C and D | No |
| Inversion | Keys 8 and 9 | No |
| Armed chord type | Colors and Discover | No |
| Stick calibration | Calibrate stick | Yes, apart from the other settings |

## For developers

Each row is a `ParamId` (`src/app/contracts/contracts.h`) with an entry in
`kDescriptors` (`src/app/parameters.cpp`). The table there fixes the order,
range, step and menu; `visible()` and `applies()` decide whether a row is
shown. The names on the screen come from `ui::display_label()` and
`display_value()`, and for the action rows from `action_label()` in
`src/ui/production_render.cpp`; they can differ from the descriptor's label.
All edits go through `commit_config()`.

These `ParamId`s have no row:

- `ChordOrder` and `ChordRetrigger`: fixed for each preset.
- `JoystickXTarget`, `JoystickYTarget`, `JoystickCurve`: the generic fields of
  an earlier version, kept for stored data.
- The `Param…` rows of the PARAM family: no factory preset uses that family.

Channels are stored from 0 and shown from 1. `Config.key` and `Config.scale`
are indexes; the names are derived from them by `config::sync_names()`.
