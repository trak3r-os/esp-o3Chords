# Joystick Reference

The joystick has twelve presets. This document says for each one what the
eight directions do, what its second value changes, how latching works, and
one thing to try. The [manual](manual.md) explains the rest of the instrument.

- [Basics](#basics)
- Play a melody: [Lead](#lead) · [Solo](#solo) · [Harp](#harp) · [Bass](#bass)
- Change the chord: [Morph](#morph) · [Pulse](#pulse) · [Colors](#colors) · [Discover](#discover) · [Voicings](#voicings)
- Add to it: [Drone](#drone) · [Bend](#bend) · [Macro](#macro)
- [The Joystick menu](#the-joystick-menu)

## Basics

**Choosing.** Hold **0** and press the key of the preset, or tap **0** for the
joystick side and turn the encoder.

| **1** Lead | **2** Solo | **3** Harp | **A** Bass |
|---|---|---|---|
| **4** Morph | **5** Pulse | **6** Colors | **B** Discover |
| **7** Voicings | **8** Drone | **9** Bend | **C** Macro |

**The second value.** On the joystick side the encoder holds the preset name
(top left). Push it once and it holds the value at the top right, if the preset
has one. Everything else is in the menu (**#**).

**Directions.** A direction counts once the stick is pushed about two thirds of
the way, and ends when it is back at about half way. Several presets
use a *clock layout*: up is the first item, and the rest follow clockwise.

| Up | Up-right | Right | Down-right | Down | Down-left | Left | Up-left |
|---|---|---|---|---|---|---|---|
| 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |

**The current chord.** Solo, Harp, Morph, Pulse, Discover and Bend work with
the chord you hold. If you hold none, they use the last one you played, and
before the first one the chord on key 1.

**Octave.** Keys **C** and **D** move the chords, and with them the Harp and the
Drone. Lead, Bass and Solo have an *Octave* row of their own.

**Scale.** Presets that play notes of the scale use the one chosen in the Chords
menu. Four of the styles have a scale of their own for this: Blues (the blues
scale), Funk (Mixolydian), Trap (natural minor) and Flamenco (harmonic minor).
The other eleven use the major scale.

**Stopping.** Holding **\*** ends everything a preset has left on.

**Changing presets.** Choosing a different preset ends what the old one was
doing and loads the factory values of the new one. Changes to the rows of a
preset last as long as it stays selected. Solo is the exception: its Style,
Speed, Octave and Runs are kept, so you can set them before a song. Velocity,
Note length, Bend range and Joy channel are shared by all presets and are kept.

---

## Lead

![Lead screen: a staircase of the scale from C to C with D highlighted, and the note D5](images/ui_lead.png)

One push plays one note. The first push plays the note that the screen shows,
the tonic; every further one moves a step through the scale. In C major that is
C5 to C6, above the chords.

| Direction | Does |
|-----------|------|
| Up, up-left, up-right | Next note |
| Down, down-left, down-right | Previous note |
| Right / left | Raise / lower the joystick velocity by 10. No note |

There are eight steps. In a scale of seven notes they lead from the tonic to the
tonic above; the blues scale, with six notes, goes one note further. After the
last step it starts again at the other end.

- **Loudness**: how far and how fast you push, scaled by Velocity.
- **Length**: with Trigger on Hold the note lasts as long as the push.
  Otherwise it lasts for Note length.
- **Second value: Source.** Which notes are on the staircase: the scale, the
  roots of the seven chord keys (Degrees), the tones of the current chord, a
  set of intervals around its root, or a pentatonic scale.
- **Latch**: off from the factory. With Sustain on Latch in the menu, each step
  stays on until you reach it again.

**Try this:** set Source to Chord tones and hold a chord. Every step now fits,
however far you walk.

---

## Solo

| At rest | Playing |
|:---:|:---:|
| ![Solo screen at rest: a dial with High, Low, Calm and Busy](images/ui_solo_idle.png) | ![Solo screen while playing: the melody drawn as a line, the chord Am and the note A5](images/ui_solo.png) |

The device improvises a melody and you steer it. It uses the notes of the scale
and lands on notes of the current chord. When you change the chord, the melody
follows.

| Stick | Effect |
|-------|--------|
| Left | Calm: fewer notes. Far left plays quarter notes |
| Middle | Eighth notes |
| Right | Busy: more notes. A third of the way triplets, two thirds of the way sixteenths |
| Up / down | The melody climbs or falls, by up to one octave above its middle or an octave and a half below. It gets there gradually |
| Distance from the centre | Loudness |

The middle is G5, above the chords. The solo is made of phrases, mostly of four
bars: an idea, a repeat or an answer, and room to breathe. When you let go in the
middle of a line, it may add one last note to finish it.

**Second value: Style.**

| Style | Sounds like |
|-------|-------------|
| **Melodic** (factory) | A singer: long notes with a few short ones, only notes of the scale |
| **Blues** | Short riffs with gaps between them, blue notes, and a shuffle in the eighth notes |
| **Bebop** | Lines of eighth notes with accents off the beat. Uses notes outside the scale to slide into chord notes |
| **Flow** | A steady stream of steps and broken chords with short breaths |

**In the menu:** *Speed* fixes the note value (Quarter, Eighth, Triplet,
Sixteenth) instead of taking it from the stick; left and right then only change
how many notes are played. *Octave* moves the middle of the melody.

**Latch**: *Runs* set to **Latched**. A push starts the solo and it goes on by
itself. Longer pushes steer it. A quick flick, shorter than a quarter of a
second, ends it.

**Try this:** set the scale to Blues and Style to Blues, go back and forth
between keys **1** and **3**, and keep the stick a little to the right.

---

## Harp

![Harp screen: twelve strings with three of them vibrating, a pointer at the string C6 and the chord Cmaj7](images/ui_harp.png)

Up to twelve strings lie across the stick, low at the bottom and high at the
top. Moving across a string plucks it, and a sweep plucks all the strings on
the way, in order.

| Stick | Effect |
|-------|--------|
| Height | Which string |
| Left / right | Nothing |
| Speed of the sweep | Loudness |

- From the factory the strings are the notes of the current chord, over about
  three octaves from C4 up: ten strings for a chord of three notes, twelve for
  bigger ones. On C they are C4, E4, G4, C5 and so on up to C7.
- The strings stay where they are when the chord changes, each one moves only to
  the nearest note of the new chord. The lowest string can therefore be any note
  of the chord: on F it is C4.
- The first push starts in the middle. Letting the stick spring back is silent.
  Pulling it through the centre to the other side plays every string.
- The strings ring on by themselves for four times the *Note length*: about one
  second from the factory.
- Keys **C** and **D** and the *Octave* row move all the strings.
- It plays on the Joy channel. The *Channel* row can move it to the Chord
  channel.

**Second value: Source.** Chord tones, Scale, Pentatonic, Degrees or Intervals.
With five or more notes to the octave the strings start an octave higher, at
C5.

**Latch**: none.

**Try this:** hold a chord, sweep up, change the chord at the top and sweep
down.

---

## Bass

![Bass screen: eight bass notes around a dial, from C2 at the top clockwise to C3](images/ui_bass.png)

The notes of the scale in the clock layout, two octaves below the chords. In C
major, up is C2, right is E2, down is G2 and up-left is C3. One note sounds at a
time.

- The note lasts as long as the push with Trigger on Hold, otherwise for Note
  length.
- The loudness is always the joystick Velocity.
- It plays on the **Chord channel**, together with your chords.

**Second value: Source**, as for Lead.

**Latch**: *Sustain* set to Latch in the menu keeps a note until you push its
direction again.

**Try this:** root and fifth are straight up and straight down. Move between
them on beats one and three.

---

## Morph

| At rest | Pushed up | Latched |
|:---:|:---:|:---:|
| ![Morph at rest on C: maj7, maj9, sus4, sus2, m, dim, 6 and add9 around the dial](images/ui_morph_idle.png) | ![Morph pushed up: C becomes Cmaj7](images/ui_morph.png) | ![Morph latched on a minor chord: the diminished form is held](images/ui_morph_latched.png) |

Hold a chord and push: the chord changes while it sounds. Notes that both
chords share keep ringing; only the others move. Let go and the written chord
comes back.

The idea of each direction is always the same:

| Up | Up-right | Right | Down-right | Down | Down-left | Left | Up-left |
|---|---|---|---|---|---|---|---|
| Seventh | Ninth | Suspended | Suspended, other way | Major becomes minor, minor becomes major | Darker: diminished | Sixth | Colour without a seventh |

What comes out depends on the chord and on its place in the scale. The dial
always shows the real outcome for the current chord. In C major:

| Key | Up | Up-right | Right | Down-right | Down | Down-left | Left | Up-left |
|---|---|---|---|---|---|---|---|---|
| **C** | Cmaj7 | Cmaj9 | Csus4 | Csus2 | Cm | Cdim | C6 | Cadd9 |
| **Dm** | Dm7 | Dm9 | Dsus4 | Dsus2 | D | Ddim | Dm6 | Dm11 |
| **Em** | Em7 | Em9 | Esus4 | Esus2 | E | Edim | Em6 | Em11 |
| **F** | Fmaj7 | Fmaj9 | Fsus4 | Fsus2 | Fm | Fdim | F6 | Fadd9 |
| **G** | G7 | G9 | Gsus4 | Gsus2 | Gm | Gdim | G6 | Gadd9 |
| **Am** | Am7 | Am9 | Asus4 | Asus2 | A | Adim | Am6 | Am11 |
| **Bdim** | Bm7b5 | Bm7 | Bsus4 | Bsus4 | Bm | Bdim7 | Bdim7 | Baug |

Scales such as Sevenths or Jazz put bigger chords on the keys. The table by
chord type:

| Written chord | Up | Up-right | Right | Down-right | Down | Down-left | Left | Up-left |
|---|---|---|---|---|---|---|---|---|
| major | maj7 or 7 | maj9 or 9 | sus4 | sus2 | m | dim | 6 | add9 |
| maj7 | maj9 | maj13 | sus4 | sus2 | m7 | dim7 | 6 | add9 |
| 7 | 9 | 13 | sus4 | sus2 | m7 | dim7 | 6 | aug |
| maj9 | maj7 | maj13 | sus4 | sus2 | m9 | dim7 | 6 | add9 |
| 9 | 7 | 13 | sus4 | sus2 | m9 | dim7 | 6 | aug |
| minor | m7 or mMaj7 | m9 | sus4 | sus2 | major | dim | m6 | m11 |
| m7 | m9 | m11 | sus4 | sus2 | 7 | m7b5 | m6 | m |
| m9 | m7 | m11 | sus4 | sus2 | 9 | m7b5 | m6 | m |
| dim | m7b5 or dim7 | m7 | sus4 | sus4 | m | dim7 | dim7 | aug or m |
| m7b5 | dim7 | m7 | sus4 | sus4 | m7 | dim7 | dim7 | aug or m |
| sus2 | maj7 or 7 | maj9 or 9 | sus4 | add9 | m | dim | 6 | add9 |
| aug | maj7 or 7 | maj9 or 9 | sus4 | sus2 | major | dim | 6 | add9 |

Where two are listed, the scale decides: maj7 on C but 7 on G, because C major
contains B and F. mMaj7 comes on the first chord of Harmonic Minor and Flamenco,
whose scale has a raised seventh. If an outcome would bring in more than one note
from outside the scale, Morph takes the nearest one that does not, so on unusual
degrees the dial can differ from this table. The sus2 row is for degrees with a
major third; on the others Morph treats it like a minor chord.

**Second value: Latch.** With *Latch on* the direction stays when you let go
and is applied to every chord you play. Push it again to return to the written
chords. Another direction replaces it.

**Try this:** hold G, push right (Gsus4) and let go. The suspension resolves by
itself.

---

## Pulse

![Pulse screen: 3-3-2 selected on the dial, its hits drawn along the bottom with a moving marker](images/ui_pulse.png)

The current chord is struck in a rhythm for as long as you push. Clockwise from
the top the rhythm gets faster, then syncopated:

| Direction | Name | Rhythm |
|-----------|------|--------|
| Up | 1/4 | On every beat |
| Up-right | 1/8 | Eighth notes, the ones off the beat softer |
| Right | 1/8T | Triplets, three to a beat |
| Down-right | 1/16 | Sixteenths, four to a beat |
| Down | Skank | Only between the beats, as in reggae |
| Down-left | 3-3-2 | Three hits in two beats: long, long, short |
| Left | 1/8. | Dotted eighths. They drift against the beat and meet it again every three beats |
| Up-left | Clave | The 3-2 son clave: five hits in one bar |

- All hits lie on the beat of the clock. The first one can be up to a beat away;
  the chord you hold rings until then.
- The distance of the push sets the loudness: from half of the chord Velocity up
  to all of it.
- Change the chord at any time. The next hit plays the new one. A chord played
  on the beat, or up to 90 ms behind it, still gets that beat.
- You can let go of the chord key. The rhythm goes on while the stick is pushed.
  If the key is still down when you release the stick, the chord goes back to
  sounding steadily.

**Second value: Latch.** With *Latch on* the rhythm goes on when you let go of
the stick. Push the same direction again to stop it, or another one to change
the rhythm. Both hands are then free for chords.

**Try this:** latch 3-3-2, then change chords only on the first beat.

---

## Colors

![Colors screen: add9 armed for the next chord, with the text push again to clear](images/chord_colors_screen.png)

A direction arms a chord type. It makes no sound. Every chord you play from
then on has that type, whatever the scale says. Push the same direction again
to go back to the chords of the scale. A **+** tag on the Play screen reminds
you that a colour is armed.

**Second value: Palette.** Thirteen sets of eight chord types:

| Palette | Up | Up-right | Right | Down-right | Down | Down-left | Left | Up-left |
|---|---|---|---|---|---|---|---|---|
| **Classic** (factory) | maj | add9 | maj7 | sus4 | m | dim | sus2 | 7 |
| **Sevenths** | maj7 | 7 | add9 | sus4 | m7 | m7b5 | dim7 | aug |
| **Extended** | add9 | maj9 | 9 | 13 | m9 | m11 | maj13 | 7 |
| **Sixths** | 6 | add9 | maj7 | sus4 | m6 | m7 | 7 | sus2 |
| **Colour** | sus2 | add9 | sus4 | maj7 | aug | dim | 7 | m7 |
| **Maj/min** | maj | maj7 | 6 | add9 | m | m7 | m6 | m9 |
| **Bright/dark** | maj7 | add9 | aug | sus4 | dim7 | m7b5 | dim | m7 |
| **Tension** | 7 | aug | sus4 | dim | maj | m | sus2 | add9 |
| **Dom/sus** | 7 | 9 | aug | dim | sus4 | sus2 | add9 | m7 |
| **Jazz** | maj7 | 9 | m7 | m7b5 | dim7 | m9 | 7 | maj9 |
| **Soul** | m7 | 9 | maj9 | add9 | m9 | 7 | maj7 | m11 |
| **Latin** | 7 | m7 | maj7 | dim | 9 | aug | add9 | m9 |
| **Gospel** | maj7 | 9 | maj9 | add9 | m7 | dim7 | m9 | 7 |

**Latch**: built in, see above.

**Try this:** in C major, arm 7 (up-left in Classic) just before key 1 on the
way to key 4. C7 pulls strongly towards F. Clear it before you play F.

---

## Discover

![Discover screen: add9 armed, and the eight chord types of the Sevenths palette sorted around the dial](images/ui_discover.png)

Discover works like Colors, but sorts the palette for the chord you played
last. At the top is the type that the ear expects on that chord, at the bottom
the one that leads furthest away. In between the order runs up-right, up-left,
right, left, down-left, down-right. The dial is sorted again after every chord,
so look before you push. With the Sevenths palette in C major:

| Chord played | Up: calmest | Next | Then | Down: strangest |
|---|---|---|---|---|
| **C**, **F** | maj7 | add9 | sus4 | m7b5 |
| **Dm**, **Em**, **Am** | m7 | sus4 | 7 | aug |
| **G** | 7 | add9 | sus4 | dim7 |
| **Bdim** | m7b5 | dim7 | m7 | add9 |

**Second value: Palette**, the same thirteen as Colors. Sevenths is the factory
choice.

**Latch**: as Colors. The type stays armed until you push it again.

**Try this:** play a chord, push up, play the same key again. If you like it,
keep it; if not, try the next one, up-right.

---

## Voicings

![Voicings screen: Open chosen among Default, Close, Drop2, Drop3, Open, Shell, Rootless and Guitar](images/ui_voicings.png)

A direction chooses how the notes of the chords are spread. A chord you are
holding changes at once.

| Direction | Voicing | What it does |
|-----------|---------|--------------|
| Up | Default | The notes as the chord is written |
| Up-right | Close | Everything within one octave of the lowest note |
| Right | Drop2 | The second note from the top moves down an octave |
| Down-right | Drop3 | The third note from the top moves down an octave. Three-note chords use Drop2 |
| Down | Open | Every other note moves down an octave |
| Down-left | Shell | Leaves out the fifth. Three-note chords stay as they are |
| Left | Rootless | Leaves out the root, and adds the ninth to bigger chords. Good with a bass player |
| Up-left | Guitar | All notes except the third move down an octave |

This is the same setting as **Voicing** in the Chords menu. It is saved. The
choice also hands the inversion back to voice leading.

**Second value**: none. **Latch**: not needed; the choice stays.

**Try this:** Sevenths scale, Shell voicing, and a separate bass sound.

---

## Drone

![Drone screen: two chords held, C3 at the top and B3 at the left](images/ui_drone.png)

Each direction switches the chord of one degree on. It keeps sounding. The same
direction again switches it off. Several can sound together.

| Up | Up-right | Right | Down-right | Down | Down-left | Left | Up-left |
|---|---|---|---|---|---|---|---|
| I | II | III | IV | V | VI | VII | I, an octave higher |

- One push from the centre switches one chord. Rolling round the edge does not
  add more.
- Held chords keep their notes when you change key or scale.
- The dial names the lowest note of each chord. They lie an octave below the
  chords of the keys.
- Choosing another preset, or holding **\***, ends all of them.

**Second value: Source.** Degrees and Scale give the chords of the scale. The
other sources build stacks from chord tones, intervals or a pentatonic scale.

**Latch**: built in. *Sustain* set to Momentary in the menu makes the chord last
only as long as the push.

**Try this:** switch on I and play the other chords over it with the keys.

---

## Bend

![Bend screen: the stick position in a square, pitch bend plus 7 semitones, vibrato 41](images/ui_bend.png)

| Stick | Effect |
|-------|--------|
| Left / right | Bends the pitch down / up |
| Up or down | Vibrato, up to half a semitone each way |

From the factory the bend jumps between the notes of the current chord, so it
always lands on a note that fits. The full push reaches 12 semitones.

- **In the menu:** *Bend snap* chooses Chord tones, Chromatic (every semitone)
  or Off (a smooth slide). *Bend range* is 2, 5, 7 or 12 semitones. *Curve* set
  to Exp makes small movements finer, Log makes them stronger. *Deadzone* sets
  how far the stick moves before anything happens. *X target* and *Y target* can
  swap the two, or send other things.
- The synthesizer has to use the same bend range. o3Chords tells it, but not
  every synthesizer listens; see the
  [manual](manual.md#midi-connections-and-channels).
- Bend and vibrato go out on the **Chord channel** and move the whole chord.
- If the bottom line says "Release the stick", let it return to the centre
  first.

**Second value**: none. **Latch**: none; the pitch returns with the stick.

**Try this:** range 2, snap Off, and lean lightly to the right at the end of a
chord.

---

## Macro

![Macro screen: the stick position in a square, CC1 mod wheel at 42 and CC11 expression at 98](images/ui_macro.png)

The stick sends two MIDI controllers on the Joy channel.

| Stick | Sends (factory) |
|-------|-----------------|
| Left / right | CC 1, modulation wheel |
| Down / up | CC 11, expression |

The centre is 64, the edges are 0 and 127. Nothing is sent until you move the
stick for the first time. When you choose another preset or hold **\***, the
controllers go back to a neutral value, so a filter or volume does not stay half
closed.

**In the menu:** *X target* and *Y target* choose Bend, Vibrato, CC or
Aftertouch; *X CC* and *Y CC* the controller numbers; *Curve* (Linear, Exp,
Log) how the values follow the stick; *Deadzone* how large the still zone is.
Aftertouch works only on the right or upper half.

**Second value**: none. **Latch**: none.

**Try this:** set X CC to 74, which many synthesizers use for the filter.

---

## The Joystick menu

Tap **#** on the joystick side. The menu shows only the rows that the active
preset uses:

| Presets | Rows |
|---------|------|
| Lead | Source, Gesture, Voices, Sustain, Mono, Octave, Vel mode, Channel, Velocity, Joy channel |
| Bass, Drone | The same without Joy channel |
| Harp | Source, Gesture, Octave, Vel mode, Channel, Note length, Velocity, Joy channel |
| Solo | Style, Speed, Octave, Runs, Velocity, Joy channel |
| Morph, Pulse | On release (the same as Latch) |
| Colors, Discover | Palette |
| Voicings | None besides the preset |
| Bend | X target, Y target, Bend snap, Bend range, Curve, Deadzone |
| Macro | X target, Y target, X CC, Y CC, Curve, Deadzone, Joy channel |

Bend and Macro show the rows that their targets need, so changing a target can
add or remove rows. Note length appears for Lead and Bass when Trigger is not
on Hold.

Lead, Harp, Bass and Drone are four settings of the same machine. By changing
*Gesture* (Clock, Walk, Sweep), *Voices*, *Sustain* and *Source* you can turn
one into another, or build a mixture such as a Harp over a pentatonic scale.

Ranges and factory values are in the
[parameter reference](parameters.md#joystick-menu).
