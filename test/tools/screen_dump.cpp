// Renders the production OLED screens through the real renderer and prints
// them to the terminal, two pixel rows per text line (half-block glyphs).
// A development aid, not a test: `./screen_dump` lists the screens of
// screens.h, `./screen_dump all` or `./screen_dump <name>...` prints them; add
// `--calls` to list the draw calls behind each screen instead of its pixels,
// or `--raw` for one character per pixel (contact_sheet.py reads that).
// `./screen_dump --film <name> <n>` prints n frames, as many ms apart as the
// device draws them: the picture `name` starts from, then what follows.
// `./screen_dump --cost` tells how long each moving screen keeps the bus busy.
// `./screen_dump --voicing` prints how chords connect per voice-leading mode.
#include "golden.h"
#include "screens.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
using screens::P;
using screens::Rig;

void print(drivers::OledSsd13xx& oled) {
  const uint8_t* b = oled.framebuffer();
  const int w = oled.framebuffer_width(), h = oled.framebuffer_height();
  auto px = [&](int x, int y) { return (b[(y >> 3) * w + x] >> (y & 7)) & 1; };
  std::string out = "+" + std::string(w, '-') + "+\n";
  for (int y = 0; y < h; y += 2) {
    out += '|';
    for (int x = 0; x < w; ++x) {
      const int top = px(x, y), bottom = px(x, y + 1);
      out += top && bottom ? "█" : top ? "▀" : bottom ? "▄" : " ";
    }
    out += "|\n";
  }
  out += "+" + std::string(w, '-') + "+\n";
  std::fputs(out.c_str(), stdout);
}

enum class View { kBlocks, kCalls, kRaw };

// --calls prints the primitives each screen issued instead of its pixels.
void show(const screens::Screen& s, View view) {
  std::printf("== %s\n", s.name);
  Rig r;
  std::vector<std::string> log;
  stub::oled_trace = view == View::kCalls ? &log : nullptr;
  screens::render(s, r);
  stub::oled_trace = nullptr;
  if (view == View::kBlocks) print(r.oled);
  else if (view == View::kRaw) std::fputs(golden::dump_screen(r.oled).c_str(), stdout);
  else for (const auto& line : log) std::printf("  %s\n", line.c_str());
}
}  // namespace

// --voicing: plays a few progressions through the real engine and prints the
// notes each chord sounded, per voice-leading mode - how the chords connect,
// which is not something a screen shows.
struct NoteTap final : midi::TransportSink {
  std::vector<uint8_t> on;
  void send_note_on(uint8_t, uint8_t note, uint8_t) override { on.push_back(note); }
  void send_note_off(uint8_t, uint8_t, uint8_t) override {}
  void send_pitch_bend(uint8_t, int16_t) override {}
  void send_control_change(uint8_t, uint8_t, uint8_t) override {}
};

void voicing_report() {
  static constexpr const char* kNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  static constexpr uint8_t kKeyIndex[] = {0, 1, 2, 4, 5, 6, 8};  // degrees 1-7 on the keypad
  struct Run { const char* title; std::vector<int> degrees; };
  const Run runs[] = {
      {"I IV V I", {1, 4, 5, 1}},
      {"I vi IV V", {1, 6, 4, 5}},
      {"ii V I vi", {2, 5, 1, 6}},
      {"I ii iii IV V vi vii I", {1, 2, 3, 4, 5, 6, 7, 1}},
  };
  for (int mode = 0; mode < 3; ++mode) {
    std::printf("== voice leading %s\n", mode == 0 ? "Off" : mode == 1 ? "Smooth" : "Common");
    for (const auto& run : runs) {
      Rig r;
      NoteTap tap;
      r.router.register_sink(&tap);
      while (r.state.config().voice_leading != mode) r.set(P::VoiceLeading, 1);
      r.set(P::Humanize, -100);  // no timing offsets: every note lands in this pass
      std::printf("  %-24s", run.title);
      for (int degree : run.degrees) {
        tap.on.clear();
        r.key(kKeyIndex[degree - 1], true);
        r.engine.loop();
        std::sort(tap.on.begin(), tap.on.end());
        std::string chord;
        for (uint8_t note : tap.on) chord += std::string(kNames[note % 12]) + std::to_string(note / 12 - 1) + " ";
        std::printf("| %-13s", chord.c_str());
        r.key(kKeyIndex[degree - 1], false);
        r.engine.loop();
      }
      std::printf("\n");
    }
  }
}

// The next picture, as long after the last one as the display needs.
void advance(const screens::Screen& s, Rig& r, int frame, uint32_t ms) {
  const uint32_t due = r.input.t + ms;
  if (s.move) s.move(r, frame);
  if (static_cast<int32_t>(due - r.input.t) > 0) r.run(due - r.input.t);
  r.draw();
}

int film(const char* name, int frames) {
  for (const auto& s : screens::all()) {
    if (std::strcmp(s.name, name) || !s.play) continue;
    Rig r;
    screens::render(s, r);
    for (int i = 0; i < frames; ++i) {
      if (i) advance(s, r, i, Rig::kFrameMs);
      std::printf("== %s+%d\n%s", s.name, i, golden::dump_screen(r.oled).c_str());
    }
    return 0;
  }
  return 1;
}

// --cost: ten seconds of each screen that moves, drawn whenever the display is
// ready for more, as main.cpp does.
void cost_report() {
  std::printf("%-20s %8s %8s %8s %6s\n", "screen", "changed", "on bus", "worst", "fps");
  for (const auto& s : screens::all()) {
    if (!s.play) continue;
    Rig r;
    screens::render(s, r);
    if (r.ui.navigation_mode != screens::Nav::Play && !r.ui.calibration_open) continue;
    screens::Panel panel;
    panel.show(r.oled.framebuffer());
    size_t changed = 0, wire = 0, worst = 0, frames = 0;
    const uint32_t start = r.input.t;
    for (uint32_t ms = Rig::kFrameMs; r.input.t - start < 10000; ++frames) {
      advance(s, r, static_cast<int>(frames), ms);
      ms = std::max<uint32_t>(Rig::kFrameMs, static_cast<uint32_t>(panel.show(r.oled.framebuffer())));
      changed += panel.changed_bytes; wire += panel.wire_bytes; worst = std::max(worst, panel.wire_bytes);
    }
    std::printf("%-20s %8zu %8zu %8zu %6.1f\n", s.name, changed / frames, wire / frames, worst,
                frames * 1000.0 / (r.input.t - start));
  }
}

int main(int argc, char** argv) {
  if (argc >= 2 && !std::strcmp(argv[1], "--cost")) { cost_report(); return 0; }
  if (argc == 4 && !std::strcmp(argv[1], "--film")) return film(argv[2], std::atoi(argv[3]));
  if (argc >= 2 && !std::strcmp(argv[1], "--voicing")) { voicing_report(); return 0; }
  if (argc < 2) {
    for (const auto& s : screens::all()) std::printf("%s\n", s.name);
    return 0;
  }
  View view = View::kBlocks;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--calls")) view = View::kCalls;
    if (!std::strcmp(argv[i], "--raw")) view = View::kRaw;
  }
  for (const auto& s : screens::all())
    for (int i = 1; i < argc; ++i)
      if (!std::strcmp(argv[i], "all") || !std::strcmp(argv[i], s.name)) { show(s, view); break; }
  return 0;
}
