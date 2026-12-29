# Hardware Checklist

The first flash of a new firmware on a real device, in order. The native tests
cover the logic; these steps cover what they cannot: wiring, timing, the panel,
the radio and the flash memory. Allow half an hour. Stop at the first step that
fails, because the later ones build on it.

You need the device, a computer with [PlatformIO](https://platformio.org), a
music program with a piano sound, and a phone or a second computer with
Bluetooth MIDI.

## Before flashing

**1. Write down the settings** of the old firmware: key, scale, tempo, voicing
and joystick preset. Step 5 compares them.

**2. Keep the old firmware.** Read the first 2 MB of the flash, which hold the
program and the settings:

```bash
python3 ~/.platformio/packages/tool-esptoolpy/esptool.py --chip esp32s3 \
    read_flash 0 0x200000 o3chords-backup.bin
```

- **Expect:** a file of exactly 2,097,152 bytes. `write_flash 0
  o3chords-backup.bin` with the same tool brings everything back.
- **Trouble:** the port is not found. Name it with `--port`, or go through
  step 3 first. An older firmware cannot read settings that a newer one has
  saved, so do not skip the backup.

**3. Try the way back in.** Hold **D** and switch the device on.

- **Expect:** the screen says "USB update" (older firmware: "DFU MODE"), and the
  board appears as a serial port on its native USB socket. Switch it off and on
  to leave.
- **Trouble:** nothing happens. The firmware on the device may be too old for
  this, or the keypad is wired differently. Make sure that you can reach the
  BOOT and RESET buttons of the board before you go on.

## Flash and boot

**4. Flash and read the log.** The log comes out of the board's UART socket, not
the one that carries MIDI.

```bash
pio run -e esp32s3 -t upload
pio device monitor -b 115200
```

- **Expect:** `NVS initialized successfully`, `OLED init OK`, `Keypad idle scan:
  raw=0x0000`, `BLE advertising started` and `Ready`. If the monitor stays
  empty, press RESET on the board.
- **Trouble:** `MCU boot` again and again is a crash loop: keep the log and put
  the backup back. A keypad scan other than `0x0000` is a stuck or shorted key.
  `No display` means the I²C wiring or the address.

**5. Compare the settings** with your notes from step 1.

- **Expect:** the same as before. Only a device that never saved anything starts
  on the factory values: C Major, 120 BPM, velocity 90, preset Solo.
- **Trouble:** factory values on a device that had others, or "Not saved" at the
  top of the System menu. Keep the backup file; the settings in it are what a
  developer needs. **Restore defaults** makes the device usable again.

## Screen and controls

**6. Screen.** Look at the map of the keys, then hold **1**.

- **Expect:** sharp text up to all four edges, no stray dots, and beat dots that
  move evenly. The chord appears without a visible delay.
- **Trouble:** the picture is shifted by two pixels or has a stripe at one side:
  set `col_offset` in `src/main.cpp` to 0. Rows of old pixels that stay, or a
  picture that freezes for a moment: look for `I2C write` in the log, shorten
  the wires, add pull-up resistors. Capitals too small to read are worth a note.

**7. Encoder.** Turn slowly, ten clicks to the right and ten to the left, with
**Velocity** in the bottom bar. Then push it.

- **Expect:** one step per click: ten up, and back to exactly the first value.
  One push moves on to the next setting.
- **Trouble:** two steps per click, or one step for two clicks: the encoder has
  another number of edges per click (`edges_per_detent`). The wrong way round:
  `kRotaryInvert` in `src/config/pins.h`. A push that counts twice: bounce.

**8. Keys.** Press all sixteen, then **1** quickly ten times, then **1** and
**5** together. Then CON and BAK.

- **Expect:** every key does what the map says, ten presses give ten chords, and
  no chord goes on after its key is up.
- **Trouble:** wrong keys: rows and columns are swapped
  (`pio run -e esp32s3_keypadtest -t upload` shows each contact). Double chords:
  bounce longer than the 4 ms and 25 ms the driver allows for.

**9. Stick.** Choose **Bass** (**0** + **A**) and push in all eight directions.
Let go each time. Then open **System → Calibrate stick**.

- **Expect:** the thumb on the dial follows the stick, each direction plays its
  own note, and nothing sounds at rest. The page reads roughly 2048 on both
  axes.
- **Trouble:** notes at rest: calibrate. Left and right or up and down swapped:
  **Stick X** or **Stick Y**. A diagonal that is hard to hit, or notes that
  repeat while you hold still: note which one, and the two numbers on the page.

## MIDI

**10. USB.** Connect the MIDI socket to the computer and play into the music
program.

- **Expect:** the device appears as **o3Chords**, the plug on the screen loses
  its **x**, and chords sound at once and stop with the key.
- **Trouble:** no device: check **System → USB** (Device) and the cable. A
  charging cable has no data lines.

**11. Bluetooth.** Connect the phone. Hold a chord and switch the phone's
Bluetooth off, let go of the key, and connect again.

- **Expect:** the Bluetooth sign goes and comes back. The phone is silent after
  the reconnection, and the next chord sounds normally. USB plays on throughout.
- **Trouble:** a note that hangs on the phone, or a device that has to be
  removed and paired again. Keep the log from `BLE disconnected` on.

**12. Endurance.** With USB and Bluetooth both connected, set **Style** to Arp
and choose **Solo** with **Runs** on Latched. Hold a chord, start the solo, and
play for five minutes. Change chords, tempo and menus while it runs.

- **Expect:** an even beat, no notes that hang, no gaps when a menu opens. After
  holding **\*** everything is silent.
- **Trouble:** stumbles on Bluetooth only are the radio; on both, the firmware.
  `MCU boot` in the log means that it restarted: note the reason number and what
  you did last.

## Memory

**13. Power cycle.** Change the key and the tempo, let everything go silent,
wait five seconds and pull the plug. Switch on again.

- **Expect:** key, tempo and preset are as you left them. Octave, inversion and
  latches are back to normal, because they are never saved.
- **Trouble:** the old values. Look for `Config save failed` in the log.

## If something fails

Write down the step, what you saw, the log around it, the panel type and the
firmware version (**System → About**). Then put the backup back if you need the
device.
