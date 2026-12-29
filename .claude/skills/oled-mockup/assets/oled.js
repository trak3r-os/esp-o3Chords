const W = 128, H = 64;
const FONT_FIRST = __FONT_FIRST__, FONT_LAST = __FONT_LAST__, GLYPH_BYTES = __GLYPH_BYTES__;
// fb::Font and fb::Ink, and the symbols of oled_framebuffer.h.
const TINY = 0, BODY = 1, TITLE = 2, HERO = 3;
const OFF = 0, ON = 1, INVERT = 2;
const FLAT = '\x83', SHARP = '\x84', DEGREE = '\x85', TRIANGLE = '\x86', HALF_DIM = '\x87', TO = '\x88',
  RIGHT = '\x89', LEFT = '\x8A', UP = '\x8B', DOWN = '\x8C', MINOR = '\x8D';
const TINY_LAST_ASCII = 0x5F, FIRST_SYMBOL = 0x83;
const fontHeight = font => [5, 7, 14, 21][font];
const fontScale = font => font === HERO ? 3 : font === TITLE ? 2 : 1;

// Glyph columns trimmed to their inked width; a space is two columns.
function glyphFor(ch, font){
  let c = ch.charCodeAt(0), table = FONT;
  if (font === TINY){
    table = FONT_TINY;
    if (c >= 97 && c <= 122) c -= 32;
    if (c >= FIRST_SYMBOL && c <= FONT_LAST) c = TINY_LAST_ASCII + 1 + c - FIRST_SYMBOL;
    else if (c < FONT_FIRST || c > TINY_LAST_ASCII) c = 63;
  } else if (c < FONT_FIRST || c > FONT_LAST) c = 63;
  let from = (c - FONT_FIRST) * GLYPH_BYTES, width = c === 32 ? 2 : 5;
  if (c !== 32){
    while (width > 1 && !table[from + width - 1]) width--;
    while (width > 1 && !table[from]){ from++; width--; }
  }
  return { width, lit: (x, y) => x >= 0 && x < width && y >= 0 && y < 7 && ((table[from + x] >> y) & 1) === 1 };
}

// Scale2x / Scale3x, as scaled_column() does it.
function scaledPixel(g, x, y, scale){
  const gx = Math.floor(x / scale), gy = Math.floor(y / scale), sx = x % scale, sy = y % scale;
  const e = g.lit(gx, gy);
  if (scale === 1) return e;
  const up = g.lit(gx, gy - 1), down = g.lit(gx, gy + 1), left = g.lit(gx - 1, gy), right = g.lit(gx + 1, gy);
  if (scale === 2 || (sx !== 1 && sy !== 1)){
    const h = sx === 0 ? left : right, hFar = sx === 0 ? right : left;
    const v = sy === 0 ? up : down, vFar = sy === 0 ? down : up;
    return h === v && h !== vFar && v !== hFar ? h : e;
  }
  if (sx === sy) return e;
  const vertical = sx === 1;
  const near = vertical ? (sy === 0 ? up : down) : (sx === 0 ? left : right);
  const far = vertical ? (sy === 0 ? down : up) : (sx === 0 ? right : left);
  const a = vertical ? left : up, b = vertical ? right : down;
  const corner = side => vertical ? g.lit(gx + side, gy + (sy === 0 ? -1 : 1))
                                  : g.lit(gx + (sx === 0 ? -1 : 1), gy + side);
  return (a === near && a !== far && near !== b && e !== corner(1)) ||
         (b === near && b !== far && near !== a && e !== corner(-1)) ? near : e;
}

function textWidth(text, font = BODY){
  let cells = 0;
  for (const ch of String(text)) cells += glyphFor(ch, font).width + 1;
  return cells ? (cells - 1) * fontScale(font) : 0;
}

class Oled {
  constructor(){ this.buf = new Uint8Array(W * H / 8); }
  clear(){ this.buf.fill(0); }
  drawText(x, page, text, invert){
    if (page >= H/8) return;
    const mask = invert ? 0xFF : 0x00;
    let col = Math.min(x, W-1);
    for (const ch of String(text)){
      if (col + 6 > W) break;
      let c = ch.charCodeAt(0);
      if (c < FONT_FIRST || c > FONT_LAST) c = 63;
      const g = (c - FONT_FIRST) * GLYPH_BYTES, base = page * W + col;
      for (let i = 0; i < 5; i++) this.buf[base + i] = FONT[g + i] ^ mask;
      this.buf[base + 5] = mask;
      col += 6;
    }
  }
  drawText2x(x, page, text, invert){
    if (page + 1 >= H/8) return;
    const mask = invert ? 0xFF : 0x00;
    let col = Math.min(x, W-1);
    for (const ch of String(text)){
      if (col + 12 > W) break;
      let c = ch.charCodeAt(0);
      if (c < FONT_FIRST || c > FONT_LAST) c = 63;
      const g = (c - FONT_FIRST) * GLYPH_BYTES;
      for (let i = 0; i < 5; i++){
        let doubled = 0;
        const b = FONT[g + i];
        for (let bit = 0; bit < 7; bit++) if (b & (1 << bit)) doubled |= (3 << (bit * 2));
        const lo = (doubled & 0xFF) ^ mask, hi = ((doubled >> 8) & 0xFF) ^ mask;
        const b0 = page * W + col, b1 = (page + 1) * W + col;
        this.buf[b0] = lo; this.buf[b0+1] = lo; this.buf[b1] = hi; this.buf[b1+1] = hi;
        col += 2;
      }
      const b0 = page * W + col, b1 = (page + 1) * W + col;
      this.buf[b0] = mask; this.buf[b0+1] = mask; this.buf[b1] = mask; this.buf[b1+1] = mask;
      col += 2;
    }
  }
  hline(x0, x1, y){
    if (y >= H || x0 >= W) return;
    if (x0 > x1){ const t = x0; x0 = x1; x1 = t; }
    if (x1 >= W) x1 = W - 1;
    const page = y >> 3, bit = 1 << (y & 7);
    for (let c = x0; c <= x1; c++) this.buf[page * W + c] |= bit;
  }
  vline(x, y0, y1){
    if (x >= W || y0 >= H) return;
    if (y0 > y1){ const t = y0; y0 = y1; y1 = t; }
    if (y1 >= H) y1 = H - 1;
    for (let y = y0; y <= y1; y++) this.buf[(y >> 3) * W + x] |= (1 << (y & 7));
  }
  fillRect(x, y, w, h, on){
    if (on === undefined) on = true;
    if (!w || !h || x >= W || y >= H) return;
    let x1 = x + w - 1, y1 = y + h - 1;
    if (x1 >= W) x1 = W - 1;
    if (y1 >= H) y1 = H - 1;
    for (let yy = y; yy <= y1; yy++){
      const page = yy >> 3, bit = 1 << (yy & 7);
      for (let xx = x; xx <= x1; xx++){
        if (on) this.buf[page * W + xx] |= bit; else this.buf[page * W + xx] &= ~bit;
      }
    }
  }
  fillLine(page, value){ const v = value === undefined ? 0xFF : value; this.buf.fill(v, page * W, page * W + W); }
  // Pixel-addressed drawing, clipped at every edge.
  plot(x, y, ink = ON){
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    const at = (y >> 3) * W + x, bit = 1 << (y & 7);
    if (ink === ON) this.buf[at] |= bit; else if (ink === OFF) this.buf[at] &= ~bit; else this.buf[at] ^= bit;
  }
  text(x, y, text, font = BODY, ink = ON){
    const scale = fontScale(font);
    for (const ch of String(text)){
      const g = glyphFor(ch, font);
      for (let col = 0; col < g.width * scale; col++, x++)
        for (let row = 0; row < 7 * scale; row++) if (scaledPixel(g, col, row, scale)) this.plot(x, y + row, ink);
      x += scale;
    }
    return x;
  }
  rect(x, y, w, h, ink = ON){
    for (let yy = y; yy < y + h; yy++) for (let xx = x; xx < x + w; xx++) this.plot(xx, yy, ink);
  }
  line(x0, y0, x1, y1, ink = ON){
    const dx = Math.abs(x1 - x0), dy = -Math.abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    for (let error = dx + dy;;){
      this.plot(x0, y0, ink);
      if (x0 === x1 && y0 === y1) return;
      const twice = 2 * error;
      if (twice >= dy){ error += dy; x0 += sx; }
      if (twice <= dx){ error += dx; y0 += sy; }
    }
  }
  px(x, y){ return (this.buf[(y >> 3) * W + x] >> (y & 7)) & 1; }
}

// --- src/ui/widgets.cpp, ported ---------------------------------------------
const div = (a, b) => Math.trunc(a / b);
const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
function textRight(o, right, y, text, font = BODY, ink = ON){ o.text(right - textWidth(text, font), y, text, font, ink); }
function textCenter(o, cx, y, text, font = BODY, ink = ON){ o.text(cx - div(textWidth(text, font), 2), y, text, font, ink); }
function textFit(o, x, y, maxWidth, text, font = BODY, ink = ON){
  text = String(text);
  while (text && textWidth(text, font) > maxWidth) text = text.slice(0, -1);
  text = text.trimEnd();
  o.text(x, y, text, font, ink);
  return textWidth(text, font);
}
function panel(o, x, y, w, h, ink = ON){
  o.rect(x + 1, y, w - 2, h, ink); o.rect(x, y + 1, 1, h - 2, ink); o.rect(x + w - 1, y + 1, 1, h - 2, ink);
}
function frame(o, x, y, w, h, ink = ON){
  o.rect(x + 1, y, w - 2, 1, ink); o.rect(x + 1, y + h - 1, w - 2, 1, ink);
  o.rect(x, y + 1, 1, h - 2, ink); o.rect(x + w - 1, y + 1, 1, h - 2, ink);
}
function circle(o, cx, cy, r, ink = ON){
  let x = r, y = 0, error = 1 - r;
  while (x >= y){
    for (const sx of [-1, 1]) for (const sy of [-1, 1]){
      o.plot(cx + sx * x, cy + sy * y, ink); o.plot(cx + sx * y, cy + sy * x, ink);
    }
    y++;
    if (error < 0) error += 2 * y + 1; else { x--; error += 2 * (y - x) + 1; }
  }
}
function disc(o, cx, cy, r, ink = ON){
  for (let dy = -r; dy <= r; dy++){
    let dx = r;
    while (dx * dx + dy * dy > r * r + div(r, 2)) dx--;
    o.rect(cx - dx, cy + dy, 2 * dx + 1, 1, ink);
  }
}
function dottedH(o, x0, x1, y, step = 2){ for (let x = x0; x <= x1; x += step) o.plot(x, y); }
function dottedV(o, x, y0, y1, step = 2){ for (let y = y0; y <= y1; y += step) o.plot(x, y); }

// style: 'plain', 'outline' (armed, latched) or 'filled' (in force).
function chipWidth(text, font = BODY){ return textWidth(text, font) + 4; }
function chip(o, x, y, text, style = 'plain', font = BODY){
  const h = fontHeight(font) + 2;
  if (style === 'filled') panel(o, x, y, chipWidth(text, font), h);
  else if (style === 'outline') frame(o, x, y, chipWidth(text, font), h);
  o.text(x + 2, y + 1, text, font, style === 'filled' ? OFF : ON);
}
function header(o, title, caption){
  o.text(1, 0, title);
  if (caption && textWidth(title) + textWidth(caption, TINY) + 8 < W) textRight(o, 127, 1, caption, TINY);
  o.rect(0, 8, W, 1);
}
function valueBar(o, y, label, value, selected, width = W){
  const ink = selected ? OFF : ON, right = width - 3, w = Math.min(textWidth(value), right - 30);
  if (selected) panel(o, 0, y, width, 9);
  textFit(o, right - w, y + 1, w, value, BODY, ink);
  textFit(o, 3, y + 1, right - w - 7, label, BODY, ink);
}
function scrollbar(o, y, h, first, visible, total){
  if (total <= visible) return;
  dottedV(o, 126, y, y + h - 1);
  const thumb = Math.max(5, div(h * visible, total));
  o.rect(125, y + div((h - thumb) * first, total - visible), 3, thumb);
}
function levelBar(o, x, y, w, h, value, min, max){
  frame(o, x, y, w, h);
  if (max <= min) return;
  const at = v => div((clamp(v, min, max) - min) * (w - 4), max - min);
  if (min < 0 && max > 0){
    const zero = at(0), now = at(value);
    o.rect(x + 2 + Math.min(zero, now), y + 2, Math.max(1, Math.abs(now - zero)), h - 4);
    o.rect(x + 2 + zero, y - 2, 1, 2);
  } else o.rect(x + 2, y + 2, at(value), h - 4);
}
// 'F#m7b5' with a large root, a raised accidental and a smaller quality.
// Returns the width; pass o = null to measure.
function chord(o, x, y, symbol, size = BODY, ink = ON){
  const m = /^([A-G]?)((?:#|b(?!\d))?)(.*)$/.exec(symbol);
  const root = m[1], accidental = root && m[2] ? (m[2] === '#' ? SHARP : FLAT) : '';
  let quality = root ? m[3] : symbol;
  if (root) quality = quality.replace(/^o/, DEGREE).replace(/b(?=\d)/g, FLAT).replace(/#/g, SHARP);
  if (root && size === TINY) quality = quality.replace(/^m(?!a)/, MINOR);
  const small = size > BODY ? size - 1 : size, gap = size === HERO ? 3 : size === TITLE ? 2 : 1;
  let at = x;
  const part = (text, font, top) => {
    if (!text) return;
    if (at > x) at += gap;
    if (o) o.text(at, top, text, font, ink);
    at += textWidth(text, font);
  };
  part(root, size, y);
  part(accidental, small, y);
  part(quality, root ? small : size, root ? y + fontHeight(size) - fontHeight(small) : y);
  return at - x;
}
function chordFit(o, x, baseline, maxWidth, symbol, largest){
  let size = largest;
  while (size > BODY && chord(null, 0, 0, symbol, size) > maxWidth) size--;
  return chord(o, x, baseline - fontHeight(size), symbol, size);
}

// `notes`: ascending MIDI numbers, a marker over each.
function piano(o, y, notes){
  const white = [0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6], black = [1, 3, 6, 8, 10], span = 54;
  let base = 36;
  if (notes.length){
    while (notes[0] < base && base >= 12) base -= 12;
    while (notes[notes.length - 1] >= base + span && notes[0] >= base + 12) base += 12;
  }
  for (let key = 0; key < 32; key++) o.rect(key * 4, y + 5, 3, 10);
  const column = note => {
    const from = note - base;
    return (div(from, 12) * 7 + white[from % 12]) * 4 + (black.includes(from % 12) ? 2 : 0);
  };
  for (let n = base; n < base + span; n++) if (black.includes((n - base) % 12)) o.rect(column(n), y + 5, 3, 5, OFF);
  for (const n of notes) if (n >= base && n < base + span) o.rect(column(n), y, 3, 4);
}

// Directions everywhere: 0=E, 1=NE, 2=N, 3=NW, 4=W, 5=SW, 6=S, 7=SE.
const DIR_X = [1, 1, 0, -1, -1, -1, 0, 1], DIR_Y = [0, -1, -1, -1, 0, 1, 1, 1];
function stick(o, cx, cy, direction = -1){
  circle(o, cx, cy, 9);
  if (direction < 0){ disc(o, cx, cy, 2); o.plot(cx, cy, OFF); return; }
  const reach = direction & 1 ? 4 : 5;
  const x = cx + DIR_X[direction] * reach, y = cy + DIR_Y[direction] * reach;
  o.line(cx, cy, x, y);
  disc(o, x, y, 3);
}
// Keys 1-9 where the stick is drawn, for "Keys as stick": the pushed one filled.
const KEY_COMPASS = [3, 2, 1, 4, -1, 0, 5, 6, 7];
function keyCompass(o, cx, cy, direction = -1){
  KEY_COMPASS.forEach((d, i) => {
    const x = cx - 7 + i % 3 * 6, y = cy - 9 + div(i, 3) * 7, pushed = direction >= 0 && d === direction;
    if (pushed) o.rect(x - 1, y - 1, 5, 7);
    o.text(x, y, String(i + 1), TINY, pushed ? OFF : ON);
  });
}
// The stick and its eight outcomes. active: filled; outlined: list of
// directions armed or latched; thumb: where the stick is, -1 at rest; keys:
// draw keys 1-9 in place of the stick.
function dial(o, cx, labels, { active = -1, outlined = [], thumb = -1, keys = false } = {}){
  const row = [29, 20, 11, 20, 29, 38, 47, 38], reach = [13, 11, 0, 11, 13, 11, 0, 11];
  if (keys) keyCompass(o, cx, 32, thumb); else stick(o, cx, 32, thumb);
  labels.forEach((label, d) => {
    if (!label) return;
    const w = chipWidth(label);
    const x = DIR_X[d] > 0 ? cx + reach[d] - 1 : DIR_X[d] < 0 ? cx - reach[d] - w + 2 : cx - div(w, 2);
    chip(o, x, row[d] - 1, label, d === active ? 'filled' : outlined.includes(d) ? 'outline' : 'plain');
  });
}

// --- Whole screens of production_render.cpp ---------------------------------
// rows: [label, value]. Six to a page, the selected one third from the top.
function menuScreen(o, title, section, rows, selected){
  const visible = 6, start = clamp(selected - 2, 0, Math.max(0, rows.length - visible));
  header(o, title, section);
  for (let i = start; i < rows.length && i < start + visible; i++)
    valueBar(o, 10 + (i - start) * 9, rows[i][0], rows[i][1], i === selected, 122);
  scrollbar(o, 10, 54, start, visible, rows.length);
}
// A number: large, with a bar, or one mark per step when there are under 16.
function numberScreen(o, title, section, value, unit, min, max){
  header(o, title, section);
  const number = String(value), w = textWidth(number, HERO), uw = textWidth(unit);
  const x = div(W - w - (uw ? uw + 5 : 0), 2);
  o.text(x, 16, number, HERO);
  o.text(x + w + 5, 30, unit);
  const steps = max - min;
  if (steps < 16){
    const pitch = div(116, steps + 1), left = div(W - pitch * (steps + 1) + 2, 2);
    for (let i = 0; i <= steps; i++)
      if (min + i === value) o.rect(left + i * pitch, 45, pitch - 2, 8); else o.rect(left + i * pitch, 51, pitch - 2, 2);
  } else levelBar(o, 4, 45, 120, 8, value, min, max);
  o.text(4, 57, String(min), TINY);
  textRight(o, 124, 57, String(max), TINY);
}
// A choice between its neighbours; pass null where the list ends.
function choiceScreen(o, title, section, before, value, after, index, count){
  header(o, title, section);
  if (before) textCenter(o, 61, 15, before);
  if (after) textCenter(o, 61, 50, after);
  panel(o, 0, 26, 122, 19);
  const large = textWidth(value, TITLE) <= 114;
  textCenter(o, 61, large ? 29 : 32, value, large ? TITLE : BODY, OFF);
  scrollbar(o, 10, 54, index, 1, count);
}
