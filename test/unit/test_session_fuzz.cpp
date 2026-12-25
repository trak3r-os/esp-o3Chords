// Whole sessions at the instrument: keys, knob, buttons, stick, menus and
// clock played at random through the calls main.cpp makes on every pass, and
// the rules that hold whatever the player does (see Session::check, rest and
// panic).
//
//   ./test_session_fuzz                         the fixed seeds, a few seconds
//   O3_FUZZ_SESSIONS=5000 ./test_session_fuzz   a long run
//   O3_FUZZ_SEED=1234 ...                       starting from that seed
//   O3_FUZZ_TRACE=1 ...                         names each seed before it plays
//
// A session that breaks a rule is cut down to the fewest steps that still
// break it, and printed. The scripted tests at the end came out of that.

#include "../framework.h"
#include "../stubs/esp_timer.h"
#include "../stubs/joy_stub.h"

#include "app/autosave.h"
#include "app/config_codec.h"
#include "app/input_context.h"
#include "app/input_joystick.h"
#include "app/parameters.h"
#include "app/production_ui.h"
#include "app/progression_modes.h"
#include "app/settings_bridge.h"
#include "drivers/oled_framebuffer.h"
#include "engine/engine.h"
#include "engine/note_ledger.h"
#include "ui/production_render.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace app;
using P = contract::ParamId;
using Nav = contract::NavigationMode;
using Action = contract::ConfirmationAction;

namespace {

// Keypad positions, row by row: 1 2 3 A / 4 5 6 B / 7 8 9 C / * 0 # D.
constexpr int kStar = 12, kZero = 13, kHash = 14, kD = 15;

int env(const char* name, int fallback) { const char* v = std::getenv(name); return v ? std::atoi(v) : fallback; }

std::string text(const char* fmt, ...) {
    char line[200];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    return line;
}

// ---------------------------------------------------------------------------
// The synth at the other end of the cable
// ---------------------------------------------------------------------------
struct Wire : midi::TransportSink {
    std::set<int> sounding;  // channel << 8 | note
    std::array<int, 16> bend{};
    uint32_t note_ons = 0;
    bool plugged = true, was_unplugged = false;
    std::string error;

    void fail(const std::string& what) { if (error.empty()) error = what; }
    void send_note_on(uint8_t ch, uint8_t n, uint8_t v) override {
        ++note_ons;
        if (ch > 15 || n > 127) fail(text("note on out of range: channel %u note %u", ch, n));
        if (v == 0 || v > 127) fail(text("note on with velocity %u", v));
        if (!sounding.insert(ch << 8 | n).second) fail(text("note %u struck again on channel %u with no note off", n, ch));
    }
    void send_note_off(uint8_t ch, uint8_t n, uint8_t) override {
        if (ch > 15 || n > 127) fail(text("note off out of range: channel %u note %u", ch, n));
        // With the cable out the attack may have got lost, and the end not.
        if (!sounding.erase(ch << 8 | n) && !was_unplugged)
            fail(text("note off for note %u, not sounding on channel %u", n, ch));
    }
    void send_pitch_bend(uint8_t ch, int16_t v) override {
        if (ch > 15 || v < -8192 || v > 8191) fail(text("pitch bend out of range: channel %u, %d", ch, v));
        else bend[ch] = v;
    }
    void send_control_change(uint8_t ch, uint8_t cc, uint8_t v) override {
        if (ch > 15 || cc > 127 || v > 127) fail(text("controller out of range: channel %u cc %u value %u", ch, cc, v));
    }
    void send_channel_pressure(uint8_t ch, uint8_t v) override {
        if (ch > 15 || v > 127) fail(text("aftertouch out of range: channel %u value %u", ch, v));
    }
    bool is_available() const override { return plugged; }

    void plug(bool in) {
        if (!in) { sounding.clear(); bend = {}; was_unplugged = true; }
        plugged = in;
    }
    std::string notes() const {
        std::string out;
        for (const int key : sounding) out += text(" %d(ch %d)", key & 0xFF, key >> 8);
        return out;
    }
};

// main.cpp's adapter from the shared note authority to the router.
struct LedgerSink : engine::NoteLedgerSink {
    midi::Router& router;
    explicit LedgerSink(midi::Router& r) : router(r) {}
    void note_on(uint8_t route, uint8_t ch, uint8_t n, uint8_t v) override {
        router.route_note_on(static_cast<uint8_t>(1u << route), ch, n, v);
    }
    void note_off(uint8_t route, uint8_t ch, uint8_t n) override {
        router.route_note_off(static_cast<uint8_t>(1u << route), ch, n, 0);
    }
};

// ---------------------------------------------------------------------------
// One boot of the firmware: what app_main() builds, in its order
// ---------------------------------------------------------------------------
struct App {
    AppState state;
    engine::Engine engine;
    midi::Router router;
    LedgerSink ledger_sink{router};
    engine::NoteLedger ledger{&ledger_sink};
    midi::BleMidi ble{router};
    midi::UsbDeviceMidi usb{router};
    JoystickState js;
    UiNavState nav;
    std::vector<engine::ProgressionStep> steps;
    InputContext ctx{state, engine, router, ble, usb, js, nav, steps, 0, &ledger};
    prod::UiState ui;
    Autosave autosave;
    drivers::OledSsd13xx oled;
    drivers::JoystickAnalog stick;
    drivers::JoystickAnalogConfig stick_cfg;

    App(Wire& wire, const contract::Config& stored) {
        state.set_config(stored);
        config::apply_to_settings(stored, state.settings());
        state.sanitize();
        engine.begin();
        engine.set_router(&router);
        engine.set_note_ledger(&ledger);
        engine.performer().set_strum_direction(engine::StrumDirection::kUp);
        router.begin();
        router.register_sink(&wire);
        apply_settings(state, engine, ble, usb);
        state.usb_role_state().apply_at_boot();
        engine.set_route_mask(router.active_route_mask());
        nav.prog_mode = static_cast<ProgressionMode>(state.config().scale);
        apply_progression_mode(engine, nav.prog_mode, state.settings());
        apply_settings(state, engine, ble, usb);
        steps = engine.progression().steps();
        nav.key_nav_mode = static_cast<KeyNavMode>(state.settings().key_nav_mode);
        prod::begin(ui, ctx);
    }
};

// ---------------------------------------------------------------------------
// Comparing configs field by field, so a failure names the field
// ---------------------------------------------------------------------------
std::string difference(const contract::Config& a, const contract::Config& b) {
#define SAME(field) if (a.field != b.field) return #field
    SAME(bpm); SAME(articulation); SAME(play_trigger); SAME(velocity); SAME(duration_ms); SAME(key); SAME(scale);
    if (std::strcmp(a.key_name, b.key_name)) return "key_name";
    if (std::strcmp(a.scale_name, b.scale_name)) return "scale_name";
    SAME(arp_rate); SAME(arp_pattern); SAME(arp_octaves); SAME(arp_gate_percent); SAME(strum_rhythm); SAME(strum_feel);
    SAME(swing); SAME(humanize); SAME(clock_source); SAME(chord_channel); SAME(lead_channel); SAME(usb_role);
    SAME(ble_enabled); SAME(voice_leading); SAME(voicing_spread); SAME(bend_range_semitones); SAME(solo_velocity);
    SAME(solo_note_length_ms); SAME(velocity_random); SAME(accent_pattern); SAME(voice_leading_complexity);
    SAME(roll_ms); SAME(roll_dir); SAME(joystick_rotation); SAME(joystick_flip_h); SAME(joystick_flip_v);
    SAME(joystick.recipe_id); SAME(joystick.x_target); SAME(joystick.y_target); SAME(joystick.curve);
    SAME(joystick.x_min); SAME(joystick.x_max); SAME(joystick.y_min); SAME(joystick.y_max); SAME(joystick.keypad_as_joy);
    SAME(joy_families.notes.source); SAME(joy_families.notes.gesture); SAME(joy_families.notes.voices);
    SAME(joy_families.notes.sustain); SAME(joy_families.notes.mono); SAME(joy_families.notes.octave);
    SAME(joy_families.notes.velocity_mode); SAME(joy_families.notes.velocity_curve); SAME(joy_families.notes.channel);
    SAME(joy_families.chord.palette); SAME(joy_families.chord.order); SAME(joy_families.chord.retrigger);
    SAME(joy_families.chord.latch); SAME(joy_families.cont.x_target); SAME(joy_families.cont.y_target);
    SAME(joy_families.cont.x_cc); SAME(joy_families.cont.y_cc); SAME(joy_families.cont.bend_snap);
    SAME(joy_families.cont.curve); SAME(joy_families.cont.deadzone);
#define SAME_AXIS(axis) SAME(joy_families.param.axis.target); SAME(joy_families.param.axis.role); \
    SAME(joy_families.param.axis.hold); SAME(joy_families.param.axis.amount)
    SAME_AXIS(up_down); SAME_AXIS(left_right); SAME_AXIS(nw_se); SAME_AXIS(ne_sw);
    SAME(joy_families.param.retrigger_on_change);
    SAME(joy_families.solo.style); SAME(joy_families.solo.speed); SAME(joy_families.solo.octave);
    SAME(joy_families.solo.latch); SAME(active_preset);
#undef SAME_AXIS
#undef SAME
    return "";
}

// ---------------------------------------------------------------------------
// What the player can do
// ---------------------------------------------------------------------------
enum class Do : uint8_t {
    KeyDown, KeyUp, Tap,               // a: key, Tap b: ms
    Turn, Push, LongPush, Bak,         // Turn a: clicks
    Stick, LetGo, Flick, Circle,       // Stick a,b: percent of travel c: ms; Flick a: direction b: ms
    Wait, Stall, Pace,                 // a: ms
    Edit,                              // a: parameter b: steps, committed as a menu would
    Menu, System,                      // a: row b: steps c: how it is left
    Layer, TapTempo, LayerTurn,        // Layer a: key b: order of release c: ms
    ClockStart, ClockStop, ClockContinue, ClockTempo, ClockLost,
    Panic, Reset, Calibrate, Reboot, Plug,
    COUNT
};
constexpr const char* kDoNames[] = {
    "KeyDown", "KeyUp", "Tap", "Turn", "Push", "LongPush", "Bak", "Stick", "LetGo", "Flick", "Circle",
    "Wait", "Stall", "Pace", "Edit", "Menu", "System", "Layer", "TapTempo", "LayerTurn",
    "ClockStart", "ClockStop", "ClockContinue", "ClockTempo", "ClockLost",
    "Panic", "Reset", "Calibrate", "Reboot", "Plug"};
static_assert(sizeof(kDoNames) / sizeof(kDoNames[0]) == static_cast<size_t>(Do::COUNT));
struct Step { Do what; int a = 0, b = 0, c = 0; };

// ---------------------------------------------------------------------------
// The player, the clock on the wall and the main loop
// ---------------------------------------------------------------------------
struct Session {
    Wire wire;
    std::unique_ptr<App> app;
    std::string error;

    uint16_t down = 0, scanned = 0;  // keys held, and what the matrix last reported
    float x = 0, y = 0;              // stick, fractions of its travel, up and right positive
    bool engaged = false;
    int turns = 0;
    std::vector<int> buttons;        // 0 push, 1 long push, 2 BAK
    uint32_t pace = 2, last_joystick = 0;
    bool calibrating = false, sampling = false;
    uint8_t informed = 0;
    uint32_t frames = 0, draw_every = 6;

    struct { bool ticking = false; double next_us = 0, interval_us = 20833.0; engine::ClockSource from = engine::ClockSource::kUsb; } clock;

    uint32_t checked_revision = ~0u;
    Settings expected{};
    std::vector<uint8_t> flash;  // the settings as last saved

    explicit Session(const contract::Config& stored = config::factory_defaults(), uint64_t start_us = 1000000) {
        g_test_time_us = start_us;
        std::srand(1);
        stub::joy_reset();
        stub::oled_trace = nullptr;
        boot(stored);
    }
    ~Session() { stub::joy_reset(); stub::oled_trace = nullptr; }

    void boot(const contract::Config& stored) {
        app.reset();
        if (!g_test_timers.empty()) fail("a timer outlived the engine");
        app = std::make_unique<App>(wire, stored);
        checked_revision = ~0u;
        scanned = 0;
        calibrating = sampling = false;
        informed = 0;
        last_joystick = 0;
    }

    void fail(const std::string& what) { if (error.empty()) error = what; }
    bool ok() const { return error.empty(); }
    const contract::Config& cfg() const { return app->state.config(); }
    static uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

    // Time goes by: timers and clock bytes arrive when they are due, not when
    // the main loop gets round to it.
    void advance(uint32_t ms) {
        const uint64_t until = g_test_time_us + ms * 1000ull;
        for (;;) {
            uint64_t next = until;
            for (const auto* t : g_test_timers) if (t->running) next = std::min(next, std::max(t->fire_at_us, g_test_time_us));
            const bool tick = clock.ticking && clock.next_us <= static_cast<double>(next);
            if (tick) next = std::max<uint64_t>(g_test_time_us, static_cast<uint64_t>(clock.next_us));
            g_test_time_us = next;
            if (tick) {
                app->engine.midi_clock().feed_byte(0xF8, clock.from);
                clock.next_us += clock.interval_us;
            }
            esp_timer_fire_pending();
            if (next == until && !tick) {
                bool due = false;
                for (const auto* t : g_test_timers) due |= t->running && t->fire_at_us <= until;
                if (!due) return;
            }
        }
    }

    // One pass of main.cpp's loop, `ms` after the last one.
    void pass(uint32_t ms) {
        if (!ok()) return;
        advance(ms);
        App& a = *app;
        const uint32_t t = now_ms();
        a.ctx.t = t;

        std::vector<drivers::KeypadEvent> events;
        for (uint8_t i = 0; i < 16; ++i)
            if ((down ^ scanned) >> i & 1u) events.push_back({i, (down >> i & 1u) != 0});
        scanned = down;
        prod::process_keypad_events(a.ctx, a.ui, events);

        for (; turns > 0; --turns) prod::encoder_turn(a.ctx, a.ui, 1);
        for (; turns < 0; ++turns) prod::encoder_turn(a.ctx, a.ui, -1);
        for (const int b : buttons) {
            if (b == 0) prod::encoder_click(a.ctx, a.ui);
            else if (b == 1) prod::encoder_long_click(a.ctx, a.ui);
            else prod::button_bak(a.ctx, a.ui);
        }
        buttons.clear();

        if (t - last_joystick >= 10) {
            last_joystick += 10;
            if (t - last_joystick >= 10) last_joystick = t;
            read_stick();
            if (a.ui.calibration_open) {
                if (!calibrating) suspend_joystick(a.ctx);
                if (a.ui.calibration_requested) {
                    a.ui.calibration_requested = false;
                    a.ui.calibration_result = drivers::CalibrationResult::Sampling;
                    a.ui.calibration_progress = 0;
                } else if (a.ui.calibration_result == drivers::CalibrationResult::Sampling) {
                    a.ui.calibration_progress = static_cast<uint8_t>(std::min(100, a.ui.calibration_progress + 5));
                    if (a.ui.calibration_progress == 100)
                        a.ui.calibration_result = x == 0 && y == 0 ? drivers::CalibrationResult::Saved
                                                                   : drivers::CalibrationResult::Unstable;
                }
                a.stick.get_xy(a.js.raw_x, a.js.raw_y);
                a.nav.dirty = true;
            } else {
                process_joystick(a.ctx, a.stick, a.stick_cfg);
            }
            calibrating = a.ui.calibration_open;
        }

        if (a.state.settings().play_trigger == PlayTrigger::kRepeat && a.nav.holding && a.nav.active_degree >= 1 &&
            a.nav.repeat_next_ms != 0 && static_cast<int32_t>(t - a.nav.repeat_next_ms) >= 0) {
            a.engine.trigger_step(static_cast<size_t>(a.nav.active_degree - 1), engine::TriggerMode::kOneShot);
            a.nav.repeat_next_ms = t + a.state.settings().note_length_ms;
            a.nav.dirty = true;
        }
        if (a.ui.reboot_pending || a.ui.dfu_reboot_pending) { restart(); return; }

        a.engine.set_route_mask(a.router.active_route_mask());
        a.engine.loop();
        const uint16_t ticks = a.engine.consume_clock_ticks();
        if (!a.ui.calibration_open) service_joystick_ticks(a.ctx, ticks);
        a.router.loop();

        const uint8_t links = wire.plugged ? 1 : 0;
        if (links & ~informed) send_bend_range(a.ctx);
        informed = links;
        a.ui.storage_overwrite_requested = false;

        const bool sounding = a.nav.holding || a.engine.held_active() || a.ledger.active_voices() != 0;
        if (a.autosave.due(t, a.nav.settings_dirty, a.nav.last_settings_change, sounding)) save();

        const bool moving = a.ui.calibration_open || a.ui.navigation_mode == Nav::Play;
        if (t - a.nav.last_ui >= (a.nav.dirty || moving ? 55u : 1000u)) {
            a.nav.last_ui = t;
            a.nav.dirty = false;
            if (draw_every && frames++ % draw_every == 0) draw();
        }
        check();
    }
    void run(uint32_t ms) {
        for (uint32_t left = ms; left && ok();) { const uint32_t dt = std::min(left, pace); pass(dt); left -= dt; }
    }

    // The driver's view of the stick: direction engages at 1200 of 1850 ADC
    // units and lets go a fifth inside that.
    void read_stick() {
        constexpr float kEngage = 1200.0f / 1850.0f;
        const float far = std::hypot(x, y);
        engaged = far > (engaged ? kEngage * 0.8f : kEngage);
        stub::joy_dir = engaged ? static_cast<int8_t>((std::lround(std::atan2(y, x) / (3.14159265f / 4)) + 8) % 8) : -1;
        stub::joy_x = static_cast<int16_t>(std::lround(x * 1850));
        stub::joy_y = static_cast<int16_t>(std::lround(-y * 1850));
    }

    void save() {
        auto snapshot = cfg();
        snapshot.revision = app->nav.settings_revision;
        flash.assign(config::encoded_size(), 0);
        size_t written = 0;
        if (!config::encode(snapshot, flash.data(), flash.size(), written)) fail("the settings cannot be saved");
        app->nav.settings_dirty = false;
        app->autosave.saved();
    }
    void restart() {
        app->engine.all_notes_off();
        app->ledger.panic();
        if (app->nav.settings_dirty) save();
        if (!wire.sounding.empty()) fail("restarting leaves notes ringing:" + wire.notes());
        const auto before = cfg();
        contract::Config stored = before;
        if (!flash.empty() && config::decode(flash.data(), flash.size(), stored).status != config::DecodeStatus::Valid)
            fail("the saved settings cannot be read back");
        const auto lost = difference(before, stored);
        if (!lost.empty()) fail("restarting loses " + lost);
        advance(600);
        boot(stored);
    }

    // -- The rules on every pass ---------------------------------------------
    void check() {
        if (!wire.error.empty()) fail(wire.error);
        const auto& c = cfg();
        const auto& s = app->state.settings();
        if (checked_revision != app->nav.settings_revision) {
            checked_revision = app->nav.settings_revision;
            if (contract::validate(c).error != contract::ValidationError::None) fail("the config in force is invalid");
            check_round_trip(c);
            std::memcpy(&expected, &s, sizeof(s));  // padding included, for memcmp
            config::apply_to_settings(c, expected);
            check_engine();
        }
        if (std::memcmp(&expected, &s, sizeof(s)) != 0) fail("Settings is not what Config says");
    }
    void check_round_trip(const contract::Config& c) {
        uint8_t blob[256];
        size_t written = 0;
        contract::Config back{};
        if (!config::encode(c, blob, sizeof(blob), written)) { fail("the config in force does not encode"); return; }
        if (config::decode(blob, written, back).status != config::DecodeStatus::Valid) { fail("an encoded config does not decode"); return; }
        const auto lost = difference(c, back);
        if (!lost.empty()) fail("encoding loses " + lost);
        contract::Config named = c;
        config::sync_names(named);
        if (std::strcmp(named.key_name, c.key_name) || std::strcmp(named.scale_name, c.scale_name)) fail("the key or scale name is stale");
    }
    void check_engine() {
        auto& e = app->engine;
        const auto& s = app->state.settings();
        const auto& c = cfg();
        if (e.channel() != s.midi_channel || e.lead_channel() != s.midi_channel_joy) fail("the engine is on another channel");
        if (e.bend_range() != s.bend_range_semitones) fail("the engine has another bend range");
        if (static_cast<uint8_t>(e.modifier().voicing_spread()) != c.voicing_spread ||
            static_cast<uint8_t>(e.modifier().voice_leading()) != c.voice_leading) fail("the engine voices chords differently");
        if (app->nav.prog_mode != static_cast<ProgressionMode>(c.scale)) fail("the progression is another scale's");
        for (const auto& step : e.progression().steps()) if (step.velocity != c.velocity) fail("a chord has another velocity");
        if (static_cast<uint8_t>(e.midi_clock().mode()) != static_cast<uint8_t>(c.clock_source)) fail("the clock follows another source");
    }

    // Everything drawn has to land on the panel: the frame buffer clips, so a
    // stray label is not a crash but a label nobody can read.
    void draw() {
        std::vector<std::string> calls;
        stub::oled_trace = &calls;
        ui::render_production_screen(app->oled, {app->ctx, app->ui});
        stub::oled_trace = nullptr;
        for (const auto& call : calls) if (!on_panel(call)) {
            if (env("O3_FUZZ_TRACE", 0) > 1) for (const auto& c : calls) std::fprintf(stderr, "    %s\n", c.c_str());
            fail("drawn outside the panel: " + call);
        }
    }
    static bool on_panel(const std::string& call) {
        int x0, y0, w, h, x1, y1, at = 0;
        char font[8], ink[8];
        if (std::sscanf(call.c_str(), "x%d y%d %7[a-z]/%7[a-z] \"%n", &x0, &y0, font, ink, &at) == 4 && at) {
            namespace fb = drivers::fb;
            const fb::Font f = font[0] == 'b' ? fb::Font::kBody : font[0] == 'h' ? fb::Font::kHero
                             : font[1] == 'i' && font[2] == 'n' ? fb::Font::kTiny : fb::Font::kTitle;
            const std::string label = call.substr(static_cast<size_t>(at), call.size() - static_cast<size_t>(at) - 1);
            if (label.empty()) return true;
            return x0 >= 0 && y0 >= 0 && x0 + fb::text_width(label.c_str(), f) <= 128 && y0 + fb::font_height(f) <= 64;
        }
        // The padding round a label, lit or cleared, may overlap the edge.
        if (std::sscanf(call.c_str(), "rect x%d y%d %dx%d", &x0, &y0, &w, &h) == 4)
            return w <= 0 || h <= 0 || (x0 >= -2 && y0 >= -2 && x0 + w <= 130 && y0 + h <= 66);
        if (std::sscanf(call.c_str(), "line %d,%d..%d,%d", &x0, &y0, &x1, &y1) == 4)
            return std::min(x0, x1) >= 0 && std::min(y0, y1) >= 0 && std::max(x0, x1) < 128 && std::max(y0, y1) < 64;
        return false;  // a kind of drawing this test does not know
    }

    // -- Hands ---------------------------------------------------------------
    void press(int key) { down |= static_cast<uint16_t>(1u << key); run(pace); }
    void release(int key) { down &= static_cast<uint16_t>(~(1u << key)); run(pace); }
    void tap(int key, uint32_t ms = 40) { press(key); run(ms); release(key); }
    void turn(int clicks) { turns += clicks; run(pace); }
    void push(int button = 0) { buttons.push_back(button); run(pace); }
    void to(float tx, float ty, uint32_t ms) {
        const float fx = x, fy = y;
        const int n = std::max<int>(1, static_cast<int>(ms / 10));
        for (int i = 1; i <= n && ok(); ++i) { x = fx + (tx - fx) * i / n; y = fy + (ty - fy) * i / n; run(10); }
    }
    void toward(int dir, uint32_t ms = 40) { to(std::cos(dir * 0.785398f), std::sin(dir * 0.785398f), ms); }
    void let_go() { to(0, 0, 30); run(20); }
    template <class F> bool edit(F&& change) {
        auto next = cfg();
        change(next);
        const bool done = commit_config(app->ctx, next);
        run(pace);
        return done;
    }
    void select(PresetId id) {
        edit([id](contract::Config& c) { c.active_preset = id; config::recall_preset(c.joy_families, id); });
    }
    // Turns to a row of the open menu; System's six actions are its last rows.
    int rows() const {
        size_t n = 0; const auto* d = parameters::all(n); int count = 0;
        for (size_t i = 0; i < n; ++i) count += parameters::visible(cfg(), d[i].id, app->ui.parameter_filter);
        return count + (app->ui.parameter_filter == contract::ParameterFilter::System ? 6 : 0);
    }
    void row(int index) { turn(-40); turn(index); }
    void leave() { for (int i = 0; i < 6 && !(app->ui.navigation_mode == Nav::Play && !app->ui.calibration_open && !app->ui.info_open); ++i) push(2); }
    void open_system() { release(kZero); release(kHash); press(kHash); run(700); release(kHash); }
    void system_action(Action action) {
        open_system();
        row(rows() - 7 + static_cast<int>(std::find(kActions, kActions + 6, action) - kActions) + 1);
        push();
    }
    static constexpr Action kActions[6] = {Action::Panic, Action::Reset, Action::Reboot, Action::Dfu, Action::Info, Action::Calibrate};
    void confirm() { turn(1); push(); }

    // -- Coming to rest --------------------------------------------------------
    uint32_t beat_ms() const { return static_cast<uint32_t>(60000.0f / app->engine.midi_clock().effective_bpm()); }

    // Nothing may start by itself for a good while.
    void stays_silent(const char* when) {
        const uint32_t before = wire.note_ons;
        run(2 * beat_ms() + 2200);
        if (wire.note_ons != before) fail(std::string("notes start by themselves ") + when + ":" + wire.notes());
        if (!wire.sounding.empty()) fail(std::string("still ringing ") + when + ":" + wire.notes());
        if (app->ledger.active_tokens() != 0)
            fail(std::string("a note is still owned ") + when + text(": %d by the stick, %d drones, %d in all",
                 app->js.note_active_count, app->js.drone_active_mask, app->ledger.active_tokens()));
        for (int ch = 0; ch < 16; ++ch) if (wire.bend[ch] != 0) fail(text("channel %d stays bent by %d ", ch, wire.bend[ch]) + when);
    }
    // Keys up, stick centred, latches off: what still rings dies away and
    // nothing follows.
    void rest() {
        if (!ok()) return;
        const uint32_t playing_pace = pace, drawn = draw_every;
        down = 0;
        let_go();
        edit([](contract::Config& c) {
            c.joy_families.chord.latch = c.joy_families.solo.latch = false;
            c.joy_families.notes.sustain = NoteSustain::kMomentary;
        });
        pace = 10;
        draw_every = 0;
        // A clock that went missing is given up after two seconds; until then a
        // solo still waits for the beat to end on.
        const uint32_t gap = std::max(2 * beat_ms() + 300, 2300u);
        // A Shot may have begun a bar at a tempo that is gone by now: allow for
        // the slowest there is, 20 BPM.
        const uint32_t limit = std::max<uint32_t>(cfg().duration_ms, 4u * cfg().solo_note_length_ms) + 5 * 3000 + gap + 1000;
        uint32_t quiet = 0, before = wire.note_ons;
        for (uint32_t waited = 0; waited < limit && quiet < gap && ok(); waited += 10) {
            run(10);
            quiet = app->ledger.active_tokens() == 0 && wire.note_ons == before ? quiet + 10 : 0;
            before = wire.note_ons;
        }
        if (quiet < gap) fail("still ringing long after everything was let go:" + wire.notes());
        stays_silent("with everything let go");
        if (app->nav.holding || app->engine.held_active()) fail("a chord counts as held with no key down");
        if (app->js.latch_active || app->js.drone_active_mask) fail("the screen shows a latch that is off");
        pace = playing_pace;
        draw_every = drawn;
    }
    // `*` held, with the chord keys and the stick still where they were.
    void panic() {
        if (!ok()) return;
        const uint32_t playing_pace = pace, drawn = draw_every;
        down &= 0x0FFF;
        run(pace); run(pace);
        press(kStar);
        run(700);
        release(kStar);
        pace = 10;
        draw_every = 0;
        if (!wire.sounding.empty()) fail("panic leaves notes ringing:" + wire.notes());
        stays_silent("after panic");
        const uint32_t before = wire.note_ons;
        down = 0;
        let_go();
        run(300);
        if (wire.note_ons != before) fail("letting go after panic plays notes:" + wire.notes());
        pace = playing_pace;
        draw_every = drawn;
    }

    // Whatever went on before, a key plays its chord and the stick its note.
    void still_plays() {
        if (!ok()) return;
        leave();
        clock.ticking = false;
        edit([](contract::Config& c) {
            c.joystick.keypad_as_joy = false;
            c.articulation = contract::Articulation::Chord;
            c.play_trigger = 1;
            c.roll_ms = 0;
            c.active_preset = PresetId::kLead;
            config::recall_preset(c.joy_families, c.active_preset);
        });
        run(100);
        press(0); run(120);
        if (wire.sounding.size() < 2) fail("a chord key no longer plays");
        release(0); run(120);
        if (!wire.sounding.empty()) fail("a chord key no longer ends its chord:" + wire.notes());
        toward(cfg().joystick_rotation & 1 ? 0 : 2); run(30);
        if (wire.sounding.size() != 1) fail("the stick no longer plays");
        let_go(); run(120);
        if (!wire.sounding.empty()) fail("the stick no longer ends its note:" + wire.notes());
    }

    void clock_byte(uint8_t status) {
        app->engine.midi_clock().feed_byte(status, clock.from);
        if (status != 0xFC) { clock.ticking = true; clock.next_us = static_cast<double>(g_test_time_us) + 1000.0; }
        run(pace);
    }

    void play(const Step& s) {
        if (!ok()) return;
        switch (s.what) {
            case Do::KeyDown: press(s.a & 15); break;
            case Do::KeyUp: release(s.a & 15); break;
            case Do::Tap: tap(s.a & 15, static_cast<uint32_t>(s.b)); break;
            case Do::Turn: turn(s.a); break;
            case Do::Push: push(0); break;
            case Do::LongPush: push(1); break;
            case Do::Bak: push(2); break;
            case Do::Stick: to(s.a / 100.0f, s.b / 100.0f, static_cast<uint32_t>(s.c)); break;
            case Do::LetGo: let_go(); break;
            case Do::Flick: toward(s.a, static_cast<uint32_t>(s.b)); let_go(); break;
            case Do::Circle:
                for (int i = 0; i < 8; ++i) toward(s.a + (s.b ? i : -i), static_cast<uint32_t>(s.c));
                break;
            case Do::Wait: run(static_cast<uint32_t>(s.a)); break;
            case Do::Stall: pass(static_cast<uint32_t>(s.a)); break;
            case Do::Pace: pace = static_cast<uint32_t>(s.a); break;
            case Do::Edit: {
                size_t n = 0;
                const auto* d = parameters::all(n);
                const auto& row = d[static_cast<size_t>(s.a) % n];
                if (!row.editable || !parameters::visible(cfg(), row.id, row.filter)) break;
                edit([&](contract::Config& c) { parameters::mutate(c, row.id, s.b); });
            } break;
            case Do::Menu: case Do::System: {
                if (s.what == Do::System) open_system();
                else if (app->ui.navigation_mode == Nav::Play) tap(kHash);
                const int n = rows() - (s.what == Do::System ? 6 : 0);
                if (n > 0) row(s.a % n);
                push();
                for (int i = 0; i < std::abs(s.b); ++i) turn(s.b > 0 ? 1 : -1);
                if (s.c == 0) leave();
                else if (s.c == 1 && app->ui.navigation_mode != Nav::Play) tap(kHash);
            } break;
            case Do::Layer: {
                leave();
                press(kZero); run(30);
                press(s.a); run(static_cast<uint32_t>(s.c));
                if (s.b == 0) { release(s.a); release(kZero); }
                else if (s.b == 1) { release(kZero); run(20); release(s.a); }
                else { down &= static_cast<uint16_t>(~(1u << s.a | 1u << kZero)); run(pace); }
            } break;
            case Do::TapTempo:
                leave();
                press(kZero);
                for (int i = 0; i < s.a; ++i) { tap(kD, 30); run(static_cast<uint32_t>(s.b)); }
                release(kZero);
                break;
            case Do::LayerTurn: leave(); press(kZero); turn(s.a); run(30); release(kZero); break;
            case Do::ClockStart: clock.from = s.a ? engine::ClockSource::kBle : engine::ClockSource::kUsb; clock_byte(0xFA); break;
            case Do::ClockContinue: clock_byte(0xFB); break;
            case Do::ClockStop: clock_byte(0xFC); if (s.a) clock.ticking = false; break;
            case Do::ClockTempo: clock.interval_us = 60e6 / (s.a * 24.0); break;
            case Do::ClockLost: clock.ticking = false; break;
            case Do::Panic: panic(); break;
            case Do::Reset: {
                system_action(Action::Reset);
                confirm();
                if (!ok()) break;
                const auto left = difference(cfg(), config::factory_defaults());
                if (!left.empty()) fail("reset does not restore " + left);
                // With Invert back to normal, a stick that is held points somewhere else.
                if (!engaged && !wire.sounding.empty()) fail("reset leaves notes ringing:" + wire.notes());
                leave();
            } break;
            case Do::Calibrate:
                system_action(Action::Calibrate);
                if (s.a & 1) push();
                run(static_cast<uint32_t>(s.b));
                if (!wire.sounding.empty()) fail("notes ring while calibrating:" + wire.notes());
                if (s.a & 2) leave(); else tap(kHash);
                break;
            case Do::Reboot: system_action(Action::Reboot); confirm(); break;
            case Do::Plug: wire.plug(s.a != 0); run(pace); break;
            case Do::COUNT: break;
        }
    }
};

// ---------------------------------------------------------------------------
// Making sessions up, and cutting them down
// ---------------------------------------------------------------------------
struct Script {
    uint32_t seed = 0;
    bool factory = true;      // boots with the factory settings, else shuffled ones
    uint64_t start_us = 1000000;
    std::vector<Step> steps;
    bool panics = false;      // how it ends
};

struct Dice {
    std::mt19937 gen;
    explicit Dice(uint32_t seed) : gen(seed) {}
    int below(int n) { return static_cast<int>(gen() % static_cast<uint32_t>(n)); }
    int from(int lo, int hi) { return lo + below(hi - lo + 1); }
    bool one_in(int n) { return below(n) == 0; }
};

contract::Config shuffled_config(uint32_t seed) {
    Dice dice(seed ^ 0x5EED);
    auto c = config::factory_defaults();
    c.active_preset = static_cast<PresetId>(dice.below(static_cast<int>(PresetId::kCount)));
    config::recall_preset(c.joy_families, c.active_preset);
    size_t n = 0;
    const auto* d = parameters::all(n);
    for (size_t i = 0; i < n; ++i)
        if (d[i].editable && d[i].id != P::JoystickRecipe && parameters::visible(c, d[i].id, d[i].filter) && dice.one_in(2))
            parameters::mutate(c, d[i].id, dice.from(-150, 150));
    if (dice.one_in(3)) c.joystick_rotation = static_cast<uint8_t>(dice.below(4));
    if (dice.one_in(3)) c.voice_leading_complexity = static_cast<uint8_t>(dice.below(101));
    config::sync_names(c);
    return c;
}

Script make_up(uint32_t seed) {
    Dice dice(seed);
    Script script;
    script.seed = seed;
    script.factory = dice.one_in(3);
    // The millisecond counter wraps after 49 days.
    if (dice.one_in(20)) script.start_us = (0x100000000ull - static_cast<uint64_t>(dice.from(500, 20000))) * 1000ull;
    script.panics = dice.one_in(3);
    struct Odds { Do what; int weight; };
    static constexpr Odds kOdds[] = {
        {Do::KeyDown, 26}, {Do::KeyUp, 20}, {Do::Tap, 12}, {Do::Turn, 8}, {Do::Push, 6}, {Do::LongPush, 1}, {Do::Bak, 4},
        {Do::Stick, 18}, {Do::LetGo, 10}, {Do::Flick, 8}, {Do::Circle, 4}, {Do::Wait, 14}, {Do::Stall, 4}, {Do::Pace, 3},
        {Do::Edit, 14}, {Do::Menu, 8}, {Do::System, 5}, {Do::Layer, 10}, {Do::TapTempo, 1}, {Do::LayerTurn, 2},
        {Do::ClockStart, 3}, {Do::ClockStop, 3}, {Do::ClockContinue, 1}, {Do::ClockTempo, 1}, {Do::ClockLost, 1},
        {Do::Panic, 1}, {Do::Reset, 1}, {Do::Calibrate, 1}, {Do::Reboot, 1}, {Do::Plug, 1}};
    int total = 0;
    for (const auto& o : kOdds) total += o.weight;
    const int length = dice.from(10, 70);
    for (int i = 0; i < length; ++i) {
        int pick = dice.below(total);
        Do what = Do::Wait;
        for (const auto& o : kOdds) if ((pick -= o.weight) < 0) { what = o.what; break; }
        Step s{what};
        switch (what) {
            // Chord keys mostly, the rest now and then.
            case Do::KeyDown: case Do::KeyUp: case Do::Tap: {
                static constexpr int kChordKeys[7] = {0, 1, 2, 4, 5, 6, 8};
                s.a = dice.one_in(4) ? dice.below(16) : kChordKeys[dice.below(7)];
                s.b = dice.one_in(8) ? 700 : dice.from(5, 250);
            } break;
            case Do::Turn: s.a = dice.one_in(6) ? dice.from(-20, 20) : dice.from(-2, 2); break;
            case Do::Stick: s.a = dice.from(-100, 100); s.b = dice.from(-100, 100); s.c = dice.from(10, 200); break;
            case Do::Flick: s.a = dice.below(8); s.b = dice.from(10, 80); break;
            case Do::Circle: s.a = dice.below(8); s.b = dice.below(2); s.c = dice.from(10, 60); break;
            case Do::Wait: s.a = dice.one_in(5) ? dice.from(500, 3000) : dice.from(5, 400); break;
            case Do::Stall: s.a = dice.from(30, 250); break;
            case Do::Pace: s.a = dice.one_in(2) ? 2 : dice.from(1, 20); break;
            case Do::Edit: s.a = dice.below(1000); s.b = dice.one_in(3) ? dice.from(-60, 60) : dice.one_in(2) ? 1 : -1; break;
            case Do::Menu: case Do::System: s.a = dice.below(40); s.b = dice.from(-4, 4); s.c = dice.below(3); break;
            case Do::Layer: s.a = dice.one_in(6) ? kD : dice.below(12); s.b = dice.below(3); s.c = dice.from(5, 200); break;
            case Do::TapTempo: s.a = dice.from(2, 7); s.b = dice.from(100, 900); break;
            case Do::LayerTurn: s.a = dice.from(-6, 6); break;
            case Do::ClockStart: case Do::ClockStop: case Do::Plug: s.a = dice.below(2); break;
            case Do::ClockTempo: s.a = dice.from(40, 260); break;
            case Do::Calibrate: s.a = dice.below(4); s.b = dice.from(50, 1500); break;
            default: break;
        }
        script.steps.push_back(s);
    }
    return script;
}

struct Outcome { std::string error; uint64_t played_ms = 0; uint32_t notes = 0; };

Outcome perform(const Script& script) {
    Session s(script.factory ? config::factory_defaults() : shuffled_config(script.seed), script.start_us);
    for (const auto& step : script.steps) s.play(step);
    s.wire.plug(true);
    if (script.panics) s.panic();
    s.rest();
    s.still_plays();
    return {s.error, (g_test_time_us - script.start_us) / 1000, s.wire.note_ons};
}

// Drops every step the failure does not need. What it says may change on the
// way as long as it is the same rule: the notes named are often others.
Script reduce(Script script, const std::string& error) {
    const auto rule = [](const std::string& e) { return e.substr(0, std::min(e.find_first_of("0123456789:"), size_t{24})); };
    const auto still_fails = [&](const Script& s) {
        const auto e = perform(s).error;
        return !e.empty() && rule(e) == rule(error);
    };
    for (Script simpler = script; !simpler.factory;) { simpler.factory = true; if (still_fails(simpler)) script = simpler; }
    if (script.start_us != 1000000) { Script s = script; s.start_us = 1000000; if (still_fails(s)) script = s; }
    if (script.panics) { Script s = script; s.panics = false; if (still_fails(s)) script = s; }
    for (size_t chunk = std::max<size_t>(1, script.steps.size() / 2);; chunk = chunk / 2) {
        for (size_t i = 0; i < script.steps.size();) {
            Script s = script;
            const auto from = s.steps.begin() + static_cast<std::ptrdiff_t>(i);
            s.steps.erase(from, from + static_cast<std::ptrdiff_t>(std::min(chunk, s.steps.size() - i)));
            if (still_fails(s)) script = s; else i += chunk;
        }
        if (chunk <= 1) break;
    }
    return script;
}

void print(const Script& script) {
    std::fprintf(stderr, "  seed %u, %s settings, starts at %llu ms, ends with %s\n", script.seed,
                 script.factory ? "factory" : "shuffled", static_cast<unsigned long long>(script.start_us / 1000),
                 script.panics ? "panic" : "rest");
    for (const auto& s : script.steps) {
        std::string note;
        if (s.what == Do::Edit) { size_t n = 0; const auto* d = parameters::all(n); note = text("  %s", d[static_cast<size_t>(s.a) % n].label); }
        std::fprintf(stderr, "    {Do::%s, %d, %d, %d},%s\n", kDoNames[static_cast<int>(s.what)], s.a, s.b, s.c, note.c_str());
    }
}

void test_random_sessions_keep_the_rules() {
    const int sessions = env("O3_FUZZ_SESSIONS", 140);
    const auto first = static_cast<uint32_t>(env("O3_FUZZ_SEED", 1));
    const int patience = env("O3_FUZZ_FAILURES", 5);
    uint64_t played_ms = 0, notes = 0, steps = 0;
    int failures = 0;
    std::set<std::string> seen;
    for (int i = 0; i < sessions && failures < patience; ++i) {
        const auto script = make_up(first + static_cast<uint32_t>(i));
        if (env("O3_FUZZ_TRACE", 0)) { std::printf("seed %u\n", script.seed); std::fflush(stdout); }
        const auto outcome = perform(script);
        played_ms += outcome.played_ms; notes += outcome.notes; steps += script.steps.size();
        if (outcome.error.empty()) continue;
        ++failures;
        const auto reduced = reduce(script, outcome.error);
        const auto error = perform(reduced).error;
        std::fprintf(stderr, "\n  %s\n", error.c_str());
        print(reduced);
    }
    std::printf("[%d sessions, %llu steps, %llu s played, %llu notes] ", sessions, static_cast<unsigned long long>(steps),
                static_cast<unsigned long long>(played_ms / 1000), static_cast<unsigned long long>(notes));
    ASSERT_EQ(failures, 0);
}

// ---------------------------------------------------------------------------
// What the random sessions found, in as few steps as it takes
// ---------------------------------------------------------------------------
#define ASSERT_KEPT(session) do { \
        if (!(session).ok()) { fprintf(stderr, "  FAIL %s:%d  %s\n", __FILE__, __LINE__, (session).error.c_str()); ++g_fail; return; } \
    } while (0)

// Sustain is a two-valued row: one press on it, and nothing on the stick could
// stop the drones any more.
void test_drones_end_when_sustain_stops_latching() {
    Session s;
    s.select(PresetId::kDrone);
    s.toward(2);
    s.let_go();
    ASSERT_FALSE(s.wire.sounding.empty());
    s.edit([](contract::Config& c) { c.joy_families.notes.sustain = NoteSustain::kMomentary; });
    ASSERT_TRUE(s.wire.sounding.empty());
    s.stays_silent("after the edit");
    ASSERT_KEPT(s);
}

// The centre only releases momentary notes, so one held across the change to
// latch had nobody left to end it.
void test_a_held_note_ends_when_sustain_becomes_latch() {
    Session s;
    s.select(PresetId::kLead);
    s.toward(2);
    ASSERT_EQ(s.wire.sounding.size(), 1u);
    s.edit([](contract::Config& c) { c.joy_families.notes.sustain = NoteSustain::kLatch; });
    s.let_go();
    s.stays_silent("with the stick back in the centre");
    ASSERT_KEPT(s);
}

// A chord-playing direction renamed the chord being held, and the key that
// started it could not find it again.
void test_a_chord_key_ends_its_chord_whatever_the_stick_drones() {
    Session s;
    s.select(PresetId::kDrone);
    s.press(0);
    s.toward(0);  // the third degree
    s.let_go();
    s.toward(0);  // and off again
    s.let_go();
    s.release(0);
    s.run(200);
    s.stays_silent("with the key up and the drone off");
    ASSERT_KEPT(s);
}

// Calibration resets the stick while a direction key is down, whose release
// then goes unnoticed: the next note played on the stick never ended.
void test_calibrating_with_a_direction_key_down_leaves_the_stick_working() {
    Session s;
    s.select(PresetId::kLead);
    s.edit([](contract::Config& c) { c.joystick.keypad_as_joy = true; });
    s.press(2);
    s.system_action(Action::Calibrate);
    s.run(100);
    s.release(2);
    s.leave();
    s.toward(2);
    ASSERT_EQ(s.wire.sounding.size(), 1u);
    s.let_go();
    s.stays_silent("with the stick back in the centre");
    ASSERT_KEPT(s);
}

// Calibration moves the stick without playing. Leaving it, by panic here, with
// the stick still pushed is not a push.
void test_leaving_calibration_with_the_stick_pushed_plays_nothing() {
    Session s;
    s.select(PresetId::kLead);
    s.system_action(Action::Calibrate);
    s.to(0.0f, 0.9f, 50);
    s.panic();  // fails when anything sounds, or starts on letting go
    ASSERT_KEPT(s);
    s.toward(2);
    ASSERT_EQ(s.wire.sounding.size(), 1u);
    s.let_go();
    s.stays_silent("with the stick back in the centre");
    ASSERT_KEPT(s);
}

// Nor does choosing another preset meanwhile.
void test_a_new_preset_does_not_free_a_stick_that_must_recentre() {
    Session s;
    s.select(PresetId::kLead);
    s.system_action(Action::Calibrate);
    s.to(0.0f, 0.9f, 50);
    s.select(PresetId::kBass);
    s.panic();
    ASSERT_KEPT(s);
}

// The synth stays bent for ever if nobody straightens it before the restart:
// the next boot believes the wheel is at rest.
void test_restarting_straightens_the_bend() {
    Session s;
    s.select(PresetId::kBend);
    s.toward(0, 100);
    s.run(100);
    ASSERT_NE(s.wire.bend[0], 0);
    s.system_action(Action::Reboot);
    s.confirm();
    ASSERT_KEPT(s);
    ASSERT_EQ(s.wire.bend[0], 0);
}

// After a panic the stick has to come back to the centre before it acts
// again. A direction key let go first must not count as that.
void test_a_direction_key_does_not_recentre_the_stick_after_panic() {
    Session s;
    s.select(PresetId::kPulse);
    s.edit([](contract::Config& c) { c.joystick.keypad_as_joy = true; });
    s.toward(3);
    s.press(4);
    s.run(600);
    s.press(kStar);
    s.run(700);
    s.release(kStar);
    s.stays_silent("after panic");
    s.release(4);
    s.stays_silent("with the stick still pushed");
    ASSERT_KEPT(s);
    s.let_go();
    const auto before = s.wire.note_ons;
    s.toward(3);
    s.run(1200);
    ASSERT_GT(s.wire.note_ons, before);
}

// Plugged in halfway through a song, the instrument gets the master's ticks but
// never saw its Start. Its Stop has to end a latched rhythm all the same, or it
// goes on by itself once the clock is given up for lost.
void test_a_stop_without_a_start_ends_what_is_latched() {
    for (const auto preset : {PresetId::kPulse, PresetId::kSolo}) {
        Session s;
        s.select(preset);
        s.edit([](contract::Config& c) { c.joy_families.chord.latch = c.joy_families.solo.latch = true; });
        s.clock.ticking = true;
        s.clock.next_us = static_cast<double>(g_test_time_us);
        s.run(1500);
        s.toward(3);
        s.run(600);
        s.let_go();
        const auto before = s.wire.note_ons;
        s.run(1500);
        ASSERT_GT(s.wire.note_ons, before);
        s.play({Do::ClockStop, 1});
        s.run(300);
        s.stays_silent("after the master's Stop");
        ASSERT_KEPT(s);
        ASSERT_FALSE(s.app->js.latch_active);
    }
}

// Moving the chords to another channel has to end them on the old one. The key
// is still down, so they go on where they now belong.
void test_a_held_chord_moves_to_the_new_channel() {
    Session s;
    s.press(0);
    s.run(100);
    const auto chord = s.wire.sounding;
    ASSERT_EQ(chord.size(), 3u);
    s.play({Do::System, 0, 3, 0});  // the first row, three clicks up
    ASSERT_EQ(s.cfg().chord_channel, 3);
    s.run(100);
    ASSERT_EQ(s.wire.sounding.size(), 3u);
    for (const int key : s.wire.sounding) ASSERT_EQ(key >> 8, 3);
    s.release(0);
    s.stays_silent("with the key up");
    ASSERT_KEPT(s);
}

// "C#sus2" ran under the number of the next key, and off the panel in the last
// column.
void test_every_chord_fits_its_place_on_the_play_screen() {
    Session s;
    std::vector<std::string> calls;
    for (int scale = 0; scale < static_cast<int>(ProgressionMode::kCOUNT); ++scale)
        for (int key = 0; key < 12; ++key) {
            s.edit([&](contract::Config& c) { c.key = static_cast<uint8_t>(key); c.scale = static_cast<uint8_t>(scale); });
            calls.clear();
            stub::oled_trace = &calls;
            ui::render_production_screen(s.app->oled, {s.app->ctx, s.app->ui});
            stub::oled_trace = nullptr;
            for (const auto& call : calls) {
                int x = 0, y = 0, at = 0;
                char font[8], ink[8];
                ASSERT_TRUE(Session::on_panel(call));
                if (std::sscanf(call.c_str(), "x%d y%d %7[a-z]/%7[a-z] \"%n", &x, &y, font, ink, &at) != 4 || !at || y < 11 || y >= 40) continue;
                const auto label = call.substr(static_cast<size_t>(at), call.size() - static_cast<size_t>(at) - 1);
                const auto size = font[0] == 'b' ? drivers::fb::Font::kBody : drivers::fb::Font::kTiny;
                // Three chord columns of 34, a rule at 101, and the A-D keys after it.
                const int column = std::min(x / 34, 3), divider = column == 3 ? 128 : column == 2 ? 101 : (column + 1) * 34;
                ASSERT_LE(x + drivers::fb::text_width(label.c_str(), size), divider);
            }
        }
    ASSERT_KEPT(s);
}

}  // namespace

int main() {
    TEST_SUITE("Session fuzz");
    RUN_TEST(test_random_sessions_keep_the_rules);
    RUN_TEST(test_drones_end_when_sustain_stops_latching);
    RUN_TEST(test_a_held_note_ends_when_sustain_becomes_latch);
    RUN_TEST(test_a_chord_key_ends_its_chord_whatever_the_stick_drones);
    RUN_TEST(test_calibrating_with_a_direction_key_down_leaves_the_stick_working);
    RUN_TEST(test_leaving_calibration_with_the_stick_pushed_plays_nothing);
    RUN_TEST(test_a_new_preset_does_not_free_a_stick_that_must_recentre);
    RUN_TEST(test_restarting_straightens_the_bend);
    RUN_TEST(test_a_direction_key_does_not_recentre_the_stick_after_panic);
    RUN_TEST(test_a_stop_without_a_start_ends_what_is_latched);
    RUN_TEST(test_a_held_chord_moves_to_the_new_channel);
    RUN_TEST(test_every_chord_fits_its_place_on_the_play_screen);
    test_print_result();
    return g_fail ? 1 : 0;
}
