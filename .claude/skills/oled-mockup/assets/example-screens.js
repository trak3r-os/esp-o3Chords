// One entry per screen. `draw(o)` issues the same calls the firmware's
// renderer would; everything else is the caption beside the panel.
const screens = [
  {
    id: 'play', title: 'PLAY', badge: 'home', tag: 'kept',
    desc: "A chord is sounding. Its name is the largest thing on the panel, the degree and the notes stand opposite, and the filled bar at the bottom is the value the encoder is holding. The header's beat marks and link icons are left out here.",
    calls: [
      ['chordFit(1, 33, HERO)', 'chord symbol: large root, raised accidental, smaller quality'],
      ['piano(36)', '32 white keys from C2, a marker over every sounding note'],
      ['valueBar(55, selected)', 'what the encoder edits'],
    ],
    draw(o) {
      o.text(1, 0, 'C');
      o.text(9, 1, 'Major', TINY);
      textRight(o, 128, 1, '120', TINY);
      chordFit(o, 1, 33, 78, 'Cmaj7', HERO);
      textRight(o, 127, 12, 'I7', TITLE);
      textRight(o, 127, 28, 'C E G B', TINY);
      piano(o, 36, [48, 60, 64, 67, 71]);
      valueBar(o, 55, 'Velocity', '110', true);
    },
  },
  {
    id: 'colors', title: 'Colors', badge: 'joystick', tag: 'kept',
    desc: "A colour is armed for the next chord: outlined, because the stick is at rest. While it is pushed the same label is filled.",
    calls: [
      ["chip('filled')", 'preset name; the filled chip is what the encoder turns'],
      ['dial(88, labels, {outlined})', 'the stick and its eight outcomes'],
      ['textCenter(56)', 'footer: what to do next'],
    ],
    draw(o) {
      chip(o, 0, 0, 'Colors', 'filled');
      textRight(o, 126, 1, 'Sevenths');
      o.text(2, 15, 'Next chord', TINY);
      o.text(2, 24, 'm7' + FLAT + '5', TITLE);
      dial(o, 88, ['add9', '7', 'maj7', 'aug', 'dim7', 'm7' + FLAT + '5', 'm7', 'sus4'], { outlined: [5] });
      textCenter(o, 64, 56, 'Push again to clear');
    },
  },
  {
    id: 'menu', title: 'Chords', badge: 'menu', tag: 'kept',
    desc: "Six rows, the selected one third from the top, and the section it belongs to in the header.",
    calls: [['menuScreen(...)', 'header, rows, selection bar and scrollbar']],
    draw(o) {
      menuScreen(o, 'Chords', 'Playing', [['Key', 'C'], ['Scale', 'Major'], ['Style', 'Chord'], ['Trigger', 'Hold'],
        ['Velocity', '110'], ['Voicing', 'Default'], ['Voice leading', 'Smooth'], ['Duration', '240 ms']], 3);
    },
  },
  {
    id: 'edit', title: 'Velocity', badge: 'edit', tag: 'kept',
    desc: "One number, as large as the panel allows, and where it stands in its range.",
    calls: [['numberScreen(...)', '3x value, bar, both limits']],
    draw(o) { numberScreen(o, 'Velocity', 'Playing', 110, '', 1, 127); },
  },
];
