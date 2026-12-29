# o3Chords User Manual

o3Chords plays chords. Each numbered key is a chord of the current key, a
joystick shapes what those chords do, and a small screen shows what is going
on. It makes no sound of its own: it sends MIDI over USB and Bluetooth to a
computer, a phone, a tablet or a synthesizer.

- [Quick start: five minutes](#quick-start-five-minutes)
- [The controls](#the-controls)
- [Key map](#key-map)
- [The 0 layer: presets and tempo](#the-0-layer-presets-and-tempo)
- [Screens](#screens)
- [Playing chords](#playing-chords)
- [The joystick](#the-joystick)
- [Clock and tempo](#clock-and-tempo)
- [MIDI connections and channels](#midi-connections-and-channels)
- [Saving and factory settings](#saving-and-factory-settings)
- [Calibrating the stick](#calibrating-the-stick)
- [Troubleshooting](#troubleshooting)

Two companion documents go deeper: the
[joystick reference](joystick-modes.md) describes the twelve presets one by
one, and the [parameter reference](parameters.md) lists every setting.

---

## Quick start: five minutes

**1. Connect.** Plug a USB-C cable into the computer. In your music software,
enable **o3Chords** as a MIDI input and load an instrument on a track that
listens to **channel 1**. A piano or an electric piano is a good first choice.
For Bluetooth, see [MIDI connections](#midi-connections-and-channels).

**2. Play a chord.** The screen shows what each key does. Hold **1**: that is
C major. Hold **4**, then **5**, then **1** again. Five seconds after the last
note the map of the keys comes back.

| The screen before you play | The screen with a chord |
|:---:|:---:|
| ![Play screen with a map of the keypad: 1 C, 2 Dm, 3 Em, 4 F, 5 G, 6 Am, 7 B diminished, 8 and 9 inversion, A and B key, C and D octave, hold star for panic, 0 for the stick and hold it for presets, # for the menu](images/ui_play_idle.png) | ![Play screen showing the chord C, its degree I, the notes C E G and a piano keyboard with the sounding keys marked](images/ui_play_held.png) |

**3. Morph it.** Hold **0** and press **4**, then let go of both. The joystick
now runs the **Morph** preset. Hold **1** and push the stick up: C becomes
Cmaj7. Let the stick go and it is C again. Try the other directions, and try
them on other keys. The names around the dial are what you will get.

**4. Pulse it.** Hold **0** and press **5** for the **Pulse** preset. Hold a
chord and push the stick: up plays quarter notes, up-right eighths, down-right
sixteenths. Keep pushing and change chords with the other hand. The rhythm
starts on the beat, so the first hit can take a moment.

**5. Solo over it.** Hold **0** and press **2** for the **Solo** preset. Play a
chord and push the stick: the device improvises a melody that fits the chord.
Left is calm, right is busy, up is high, down is low. This is also the preset a
new device starts with.

| Morph | Pulse | Solo |
|:---:|:---:|:---:|
| ![Morph screen: C turned into Cmaj7 by pushing up, with the eight outcomes around the dial](images/ui_morph.png) | ![Pulse screen: the 3-3-2 rhythm selected, with its hits drawn along the bottom](images/ui_pulse.png) | ![Solo screen: the melody drawn as a line, and the current note A5](images/ui_solo.png) |

**If something does not stop**, hold **\*** for a moment. That silences
everything.

---

## The controls

| Control | What it does |
|---------|--------------|
| 4×4 keypad | Chords, key, octave, inversion, menus |
| Joystick | Whatever the active preset says |
| Encoder (the knob) | Turn to change a value or move through a list. Push to go to the next value or to confirm |
| **CON** | Confirm. Exactly the same as pushing the encoder |
| **BAK** | Back |
| Screen | Shows the chord, the preset or the menu |

The joystick has no button. Anything another instrument would put on a stick
button is on the encoder push. A long push on the encoder or on CON does the
same as a short one.

---

## Key map

```
   1    2    3    A
   4    5    6    B
   7    8    9    C
   *    0    #    D
```

| Key | Tap or press | Hold |
|-----|--------------|------|
| **1 – 7** | Play the seven chords of the scale | The chord sounds while the key is down (Trigger: Hold) |
| **8** / **9** | Previous / next inversion | |
| **A** / **B** | Key up / down one semitone | |
| **C** / **D** | Octave up / down, from -3 to +3 | |
| **0** | Switch between the chord side and the joystick side of the Play screen | Open the [0 layer](#the-0-layer-presets-and-tempo) |
| **\*** | Back, inside a menu. Nothing on the Play screen | **Silence everything** and return to the Play screen |
| **#** | Open the menu. Inside a menu: close it | Open the **System** menu |

"Hold" for **0**, **\*** and **#** means about two thirds of a second. The 0
layer appears as soon as you press 0; the time only decides whether letting go
also switches sides.

- The chord keys keep working inside the menus, so you can hear a setting while
  you change it. They are off while a confirmation, the About page or the
  calibration page is open.
- With Trigger on Hold, a change of key, octave or inversion re-strikes the
  chord you are holding.
- **D held while you switch the device on** starts USB download mode, which is
  only for installing firmware.

### Encoder, CON and BAK

| | On the Play screen | In a list | On a single value |
|---|---|---|---|
| Turn | Change the value in the bottom bar | Move through the list | Change the value |
| Push, or **CON** | Go to the next value | Open the row. Rows with two values switch at once | Back to the list |
| **BAK** | Go to the previous value | Back to the Play screen | Back to the list |

Turning faster takes larger steps on long numeric ranges. Lists of names always
move one step at a time.

On the chord side, the bottom bar goes through **Velocity, Trigger, Duration,
Chord channel, Style, Scale, Key, Voicing, Voice leading** and **Roll**. Values
that have no effect at the moment are skipped. On the joystick side it holds
the preset and, for most presets, one more value of that preset.

### Keys as stick

![The keypad map with Keys as stick on: arrows on the keys 1 to 9, pointing away from key 5](images/ui_keys_map.png)

**System → Keys as stick** turns the number keys into joystick directions, laid
out like a compass around key **5**: **2** is up, **6** right, **8** down, **4**
left, and the corners are the diagonals. **5** is the centre. A key counts as a
full push.

- In this mode the number keys play no chords, and **8** and **9** do not change
  the inversion. **A** to **D**, **\***, **0** and **#** work as always.
- The stick itself keeps working.
- Bend and Macro need a position, not a direction, so only the stick moves them.
- In Harp, the upper keys strum up and the lower keys strum down.

---

## The 0 layer: presets and tempo

![The 0 layer: twelve preset names laid out like the keypad, with Harp selected, the tempo 120 BPM, four beat dots and a Tap label for key D](images/ui_layer.png)

Hold **0** on the Play screen. The screen shows the twelve joystick presets in
the same places as the keys. While you keep 0 down:

| Do this | Result |
|---------|--------|
| Press **1 – 9**, **A**, **B** or **C** | Choose a preset and go to the joystick side |
| Tap **D** in time, two times or more | Set the tempo. It averages up to five taps; after a pause of two seconds it starts again |
| Turn the encoder | Change the tempo |

| **1** Lead | **2** Solo | **3** Harp | **A** Bass |
|---|---|---|---|
| **4** Morph | **5** Pulse | **6** Colors | **B** Discover |
| **7** Voicings | **8** Drone | **9** Bend | **C** Macro |

If you only looked, just let go: after a longer hold nothing changes. A short
tap on 0 switches sides instead. When the tempo comes from outside, the tempo
controls answer "Ext clock", and the layer shows **Ext** instead of the Tap box.

---

## Screens

### Play screen, chord side

The top line shows the key, the scale, four dots that count the beat, the
tempo, and the connections: a plug for USB and the Bluetooth sign. A plug with
an **x** means that nothing is connected. A tempo of **--** means that the
device waits for an outside clock.

A tag in the top line reminds you of something the joystick has left on: **+**
and a chord type for an armed colour, or the name of the preset for a latched
Morph, Pulse, Solo or Drone.

When nothing has sounded for five seconds, the screen is a map of the keypad:
the chords on **1** to **7**, and what the other keys do. While you play, it
shows the chord:

| Part | Shows |
|------|-------|
| Large, left | The name of the chord |
| Large, right | Its degree in the key (I to VII) |
| Below the degree | The notes, or the octave and inversion when you have changed them |
| Keyboard | A mark over each key that is sounding |
| Bottom bar | The value the encoder holds |

| Octave and inversion changed | A colour armed for the next chord |
|:---:|:---:|
| ![Play screen with the chord Dm9, octave plus two and first inversion shown under the degree](images/ui_play_register.png) | ![Play screen with the chord Dadd9 and a small tag, plus add9, in the top line](images/ui_play_armed.png) |

All note names use sharps, never flats: E flat appears as D#.

### Play screen, joystick side

Tap **0** to get here. Each preset has its own picture: a dial with the outcome
of each direction, a staircase, strings, a melody line or a square. The preset
name is at the top left. Whatever is drawn as a filled block is either the
value the encoder holds or the choice in force. The bottom line says in a few
words what the stick does.

### Menus

Tap **#**. From the chord side you get the **Chords** menu, from the joystick
side the **Joystick** menu. Hold **#** for the **System** menu.

| A list | A number | A list of names |
|:---:|:---:|:---:|
| ![The Chords menu with the rows Key, Scale, Style, Trigger, Velocity and Voicing](images/select_list_screen.png) | ![Velocity at 95 with a bar from 1 to 127](images/edit_value_screen.png) | ![The Scale list with Bossa Nova selected between Salsa and Bachata](images/ui_edit_scale.png) |

Rows that would do nothing with the current settings are hidden. The word at
the top right names the group the row belongs to. Every change is heard at
once; there is nothing to confirm. All rows are in the
[parameter reference](parameters.md).

### Changing the key

![The key wheel: twelve keys in a circle with C selected, and a suggestion to move to F by way of Dm](images/ui_edit_key_ideas.png)

**Key** opens a circle of fifths. Neighbours on the circle sound closely
related. If you hold a chord while this screen is open, it suggests a key that
the chord leads to, and a chord to pass through on the way ("via").

### Short messages

![A pop-up with the title KEY and the text C# Major](images/ui_toast_key.png)

Changes made with a single key appear for about a second: key, octave,
inversion, preset, tempo, latch on or off, voice leading, panic. After a visit
to the menus, "Settings / Saved" confirms that your changes are stored.

Others tell you why something happens, or does not:

| Message | Meaning |
|---------|---------|
| Pulse latched / Hold \* to stop | You have left the joystick screen while a latched preset goes on. The same for Morph, Solo and Drone |
| Pulse / Latch released | It has stopped |
| No clock / Waiting for sync | Something that plays in time was started, but no outside clock arrives. See [Clock](#clock-and-tempo) |
| Clock stopped / Waiting for Start | The outside clock is there, but its transport is stopped |
| Not saved / See System menu | See [Saving](#saving-and-factory-settings) |

If you hold a chord while nothing is connected, the screen says "Connect USB or
Bluetooth".

---

## Playing chords

### Scale

**Scale** decides which seven chords are on keys 1 to 7. There are 22 choices.

- **Seven modes**: Major, Natural Minor, Harmonic Minor, Dorian, Mixolydian,
  Sus2 and Sevenths. Key 1 is the first degree, key 2 the second, and so on.
- **Fifteen styles**: Salsa, Bossa Nova, Bachata, Reggaeton, Jazz, Neo Soul,
  Gospel, Lofi, Blues, Funk, R&B, Pop, Trap, Motown and Flamenco. Here the keys
  hold a progression typical of the style, so you can start by playing them in
  order. Jazz in C gives Dm7, G7, Cmaj7, Am7, Em7, F7 and Bmaj9.

The melodic joystick presets follow the scale. Under the styles they use the
major scale of the key, except where that would clash with the chords: Blues
gives them the blues scale, Funk Mixolydian, Trap natural minor and Flamenco
harmonic minor.

### Trigger

| Trigger | The chord |
|---------|-----------|
| **Hold** (factory) | Sounds while the key is down |
| **Shot** | Sounds for the time set in Duration |
| **Repeat** | Is struck again every Duration while the key is down |

### Style

| Style | What happens |
|-------|--------------|
| **Chord** | All notes together |
| **Strum** | The notes one after another, Strum time apart. Strum rhythm adds a repeating pattern while the key is held |
| **Arp** | One note at a time in tempo, with its own rate, pattern, octaves and gate |

Arpeggios and strum rhythms go round and round on the beat while the key is
down, with Trigger on Hold or on Repeat. With Shot they play one round, one bar
at most.

### Octave, inversion and voice leading

The **octave** is yours: keys **C** and **D** set it, and nothing else moves
it.

The **inversion** decides which note of the chord is lowest. **Voice leading**
chooses it for you, so that the hands of an imaginary pianist move as little as
possible:

| Voice leading | I – IV – V – I in C major |
|---------------|---------------------------|
| **Off** | C E G – F A C – G B D – C E G |
| **Smooth** (factory) | C E G – C F A – B D G – C E G |
| **Common** | Like Smooth, but notes shared by both chords stay put first. On plain three-note chords you will rarely hear a difference |

Keys **8** and **9** set the inversion by hand: AUTO, ROOT, 1ST, 2ND and so on,
as many as the chord has notes. AUTO gives the choice back to voice leading.
With voice leading Off there is no AUTO.

Voice leading stays close to the octave you chose, so a long progression never
creeps up or down.

---

## The joystick

Choose a preset with the [0 layer](#the-0-layer-presets-and-tempo), or turn the
encoder on the joystick side.

| Preset | In one line |
|--------|-------------|
| **Lead** | Up and down walk through the scale, one note per push |
| **Solo** | The device improvises over your chord while you steer |
| **Harp** | Sweep the stick across strings tuned to your chord |
| **Bass** | Eight bass notes, one per direction |
| **Morph** | Changes the held chord while you push |
| **Pulse** | Plays the chord in one of eight rhythms |
| **Colors** | Sets a chord type for the chords you play next |
| **Discover** | The same, with the chord types sorted for the current chord |
| **Voicings** | Spreads the notes of the chords in eight ways, also of the one you hold |
| **Drone** | Each direction switches a sustained chord on or off |
| **Bend** | Left and right bend the pitch, up and down add vibrato |
| **Macro** | Two MIDI controllers, one per axis |

Good to know:

- **Latch.** Morph and Pulse have the value **Latch** next to the preset name.
  Push the encoder to reach it and turn it on: the effect then stays when you
  let go of the stick. Push the same direction again to end it. Solo has the
  same option in its menu, as **Runs**; a quick flick of the stick ends it.
  Holding **\*** ends any of them.
- **Colours stay armed.** A chord type chosen with Colors or Discover applies to
  every chord from then on, not only to the next one. Push the same direction
  again to clear it.
- **A new preset starts fresh.** Choosing a different preset loads that
  preset's factory values. The changes you made to its menu rows are kept only
  while the preset stays selected. Solo keeps its style and its other rows.
  Velocity, note length, bend range and the MIDI channels are shared and stay.
- After a panic, let the stick return to the centre before you use it again.

The [joystick reference](joystick-modes.md) has a page for each preset.

---

## Clock and tempo

Arpeggios, strum rhythms, Pulse and Solo follow one clock. The dots at the top
of the Play screen show the beat.

Set the tempo with **0 + D** (tap), **0 + encoder**, or the **Tempo** row at the
end of the Chords menu. The range is 20 to 300 BPM.

**System → Clock** chooses where the tempo comes from:

| Clock | Behaviour |
|-------|-----------|
| **Internal** | The device's own tempo |
| **Auto** (factory) | Follows MIDI clock when some arrives over USB or Bluetooth. Two seconds after it stops, the device's own tempo takes over |
| **External** | Follows MIDI clock only. Until some arrives, the tempo reads **--** |

Without a running clock, plain chords play as usual. An arpeggio sounds its
first note and a strum rhythm its first strum when you press the key; the rest,
Pulse and Solo wait for the clock. A message says so.

If clock arrives over more than one connection, the first one is used. MIDI
Stop ends everything that is sounding. After Start, an arpeggio whose key is
still down goes on, but latched rhythms have to be switched on again.

---

## MIDI connections and channels

USB and Bluetooth work at the same time and carry the same notes.

### USB

**System → USB** has three values. A change needs a restart; the System menu
shows "Restart needed" until then.

| USB | Use |
|-----|-----|
| **Device** (factory) | For a computer, tablet or phone. The device appears as **o3Chords** |
| **Host** | For plugging a USB MIDI keyboard or synthesizer into o3Chords. The device plays it, and what the keyboard sends (notes, pitch bend and controllers) is passed on over Bluetooth. Its clock can set the tempo. The plug in the top line shows that an instrument is connected. The port cannot talk to a computer at the same time |
| **Off** | No USB MIDI |

### Bluetooth

Bluetooth is on from the factory and shows up as **o3Chords**. Connect from
inside your music software or the Bluetooth MIDI page of your system; on a Mac
that is *Audio MIDI Setup → MIDI Studio → Bluetooth*. The pairing is
remembered. **System → Bluetooth** turns it off and on without a restart.

In the System menu, USB and Bluetooth show **linked**, **waiting** (nobody
connected) or **retrying** (the other side has stopped accepting data).

### Channels

| Channel | Where to set it | Carries |
|---------|-----------------|---------|
| **Chord channel** (1) | System menu | Chords, Morph, Pulse, Bass, Drone, and the pitch bend and vibrato of Bend |
| **Joy channel** (1) | Joystick menu, in the presets that use it | Lead, Harp, Solo and the controllers of Macro |

Both are 1 from the factory, so one instrument plays everything. Set the Joy
channel to 2 to give the solo its own sound.

**Pitch bend range.** Bend expects the synthesizer to bend by the number of
semitones set in **Bend range** (12 from the factory). o3Chords sends that
number when it connects, but not every synthesizer obeys. If bends land on
wrong notes, set the same range in the synthesizer.

---

## Saving and factory settings

Settings save themselves. They are written about one second after your last
change, and the device waits for a short silence so that saving does not
disturb the music. Do not switch off in the middle of a held chord right after
an important change; let it ring out first.

**Saved:** everything in the three menus, including the chosen preset and the
Voicing set with the Voicings preset.
**Not saved:** the octave, the inversion, an armed colour, and anything
latched.

**System → Restore defaults** brings back the factory settings. It also resets
the octave and the inversion. Your stick calibration stays.

![A question: Restore defaults? Replaces all your settings. Cancel is selected, Confirm is next to it](images/ui_confirm_reset.png)

Actions that interrupt your playing ask first. Turn to **Confirm** and push, or
press **BAK** to cancel.

| Setting | Factory value |
|---------|---------------|
| Key, scale | C Major |
| Style, trigger | Chord, Hold |
| Velocity | 90 (chords), 100 (joystick) |
| Voicing, voice leading | Default, Smooth |
| Tempo, clock | 120 BPM, Auto |
| Channels | 1 and 1 |
| USB, Bluetooth | Device, On |
| Joystick preset | Solo |

If a **Not saved** message appears, the stored settings could not be read or
written. The device keeps playing. To start again with a clean memory, hold
**#** and choose **Restore defaults**.

---

## Calibrating the stick

Do this once if notes start by themselves, if a direction is hard to reach, or
if Bend is out of tune at rest.

![The calibration page: a circle with the stick position as a dot, and the text Let go of the stick, press to measure](images/ui_calibration.png)

1. Hold **#** for the System menu and choose **Calibrate stick**, the last row.
2. Take your hand off the stick and push the encoder.
3. Wait two seconds. The page says **Centre saved**. Push again to close it.

If the stick moved, the page says so; push to try again. **BAK**, **\*** or
**#** leave without saving. While this page is open the stick plays nothing.

If left and right, or up and down, are swapped, set **Stick X** or **Stick Y**
to Inverted in the System menu.

---

## Troubleshooting

| Problem | What to try |
|---------|-------------|
| No sound | Check that your software has **o3Chords** enabled as an input, and that the track listens to channel 1. A plug with an **x** on the screen means nothing is connected |
| Chords sound, the solo or the lead does not | The Joy channel differs from the track's channel. See [Channels](#channels) |
| The arpeggio plays one note and stops, Pulse or Solo is silent, plain chords work | The device waits for an outside clock: the tempo reads **--**, or the clock's transport is stopped. Press play there, or set **Clock** to Auto or Internal |
| The tempo cannot be changed ("Ext clock") | The device follows an outside clock. Stop that clock, or set **Clock** to Internal |
| Pulse starts late | It waits for the next beat. That is intended |
| The chords have changed their type and stay that way | A colour is armed: look for a **+** tag in the top line. Push the same direction again in Colors or Discover. If the tag says **Morph**, Morph is latched: push its direction again, or hold **\*** |
| Number keys no longer play chords | **Keys as stick** is on in the System menu |
| Something plays by itself | A tag in the top line names a latched preset. Hold **\*** to stop it |
| A chord or note hangs | Hold **\*** |
| Bends land on wrong notes | Set the synthesizer's bend range to the value of **Bend range** |
| The stick plays by itself, or does not reach a direction | [Calibrate the stick](#calibrating-the-stick) |
| My changes to a preset are gone | Choosing another preset loads factory values. See [The joystick](#the-joystick) |
| Bluetooth no longer connects | Remove o3Chords from the list of devices on the computer or phone, and connect again |
| "Restart needed" in the System menu | The USB setting has changed. Choose **Restart** |
| "Not saved" | See [Saving](#saving-and-factory-settings) |
| Everything seems wrong | **System → Restore defaults** |
| The computer does not see the board for a firmware update | Hold **D** while switching on, or use **System → Update firmware** |
