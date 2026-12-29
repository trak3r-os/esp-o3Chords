#pragma once
// A player for the joystick suites: a simulated stick with the driver's
// thresholds, keys, and a clock that runs at the main loop's 10 ms joystick
// cadence. Positions are fractions of full travel, up and right positive.

#include "../stubs/joy_stub.h"
#include "../stubs/esp_timer.h"

#include "app/config_codec.h"
#include "app/input_context.h"
#include "app/input_joystick.h"
#include "app/joy_live.h"
#include "app/joystick_state.h"
#include "app/production_ui.h"
#include "app/progression_modes.h"
#include "app/settings_bridge.h"
#include "app/state.h"
#include "app/ui_state.h"
#include "drivers/joystick_analog.h"
#include "engine/engine.h"
#include "engine/music_theory.h"
#include "engine/note_ledger.h"
#include "midi/ble_midi.h"
#include "midi/router.h"
#include "midi/usb_device_midi.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace joytest {

using namespace app;

struct Capture : midi::TransportSink {
    struct Msg { char type; uint8_t ch, a, b; uint32_t t; };  // n(ote on) f(off) c(c) a(ftertouch)
    std::vector<Msg> msgs;
    std::vector<int> bends;
    std::map<int, int> sounding;  // channel << 8 | note -> how many times
    uint32_t now = 0;
    void send_note_on(uint8_t ch, uint8_t n, uint8_t v) override {
        msgs.push_back({'n', ch, n, v, now}); ++sounding[ch << 8 | n];
    }
    void send_note_off(uint8_t ch, uint8_t n, uint8_t v) override {
        msgs.push_back({'f', ch, n, v, now}); sounding.erase(ch << 8 | n);
    }
    void send_pitch_bend(uint8_t, int16_t v) override { bends.push_back(v); }
    void send_control_change(uint8_t ch, uint8_t cc, uint8_t v) override { msgs.push_back({'c', ch, cc, v, now}); }
    void send_channel_pressure(uint8_t ch, uint8_t v) override { msgs.push_back({'a', ch, v, 0, now}); }

    int count(char type) const {
        return static_cast<int>(std::count_if(msgs.begin(), msgs.end(), [&](const Msg& m) { return m.type == type; }));
    }
    std::vector<int> notes() const {
        std::vector<int> out;
        for (const auto& m : msgs) if (m.type == 'n') out.push_back(m.a);
        return out;
    }
    std::vector<int> notes(int channel) const {
        std::vector<int> out;
        for (const auto& m : msgs) if (m.type == 'n' && m.ch == channel) out.push_back(m.a);
        return out;
    }
    // When something was struck on `channel`; a strum's or a humanised chord's
    // notes count as one.
    std::vector<uint32_t> onsets(int channel) const {
        std::vector<uint32_t> out;
        for (const auto& m : msgs)
            if (m.type == 'n' && m.ch == channel && (out.empty() || m.t - out.back() > 40)) out.push_back(m.t);
        return out;
    }
    int last_cc(uint8_t cc) const {
        int v = -1;
        for (const auto& m : msgs) if (m.type == 'c' && m.a == cc) v = m.b;
        return v;
    }
    int last_velocity() const {
        int v = -1;
        for (const auto& m : msgs) if (m.type == 'n') v = m.b;
        return v;
    }
    void clear() { msgs.clear(); bends.clear(); }
};

// main.cpp's adapter from the shared note authority to the router.
struct LedgerSink : engine::NoteLedgerSink {
    midi::Router& router;
    explicit LedgerSink(midi::Router& r) : router(r) {}
    void note_on(uint8_t, uint8_t ch, uint8_t n, uint8_t v) override { router.note_on(ch, n, v); }
    void note_off(uint8_t, uint8_t ch, uint8_t n) override { router.note_off(ch, n, 0); }
};

struct Player {
    static constexpr float kEngage = 1200.0f / 1850.0f, kLetGo = kEngage * 0.8f;
    static constexpr uint32_t kPassMs = 10;

    AppState app_state;
    engine::Engine engine;
    midi::Router router;
    midi::BleMidi ble{router};
    midi::UsbDeviceMidi usb{router};
    JoystickState js;
    UiNavState nav;
    std::vector<engine::ProgressionStep> play_prog;
    LedgerSink ledger_sink{router};
    engine::NoteLedger ledger{&ledger_sink};
    InputContext ctx{app_state, engine, router, ble, usb, js, nav, play_prog, 0, &ledger};
    prod::UiState ui;
    Capture out;
    drivers::JoystickAnalog joystick;
    drivers::JoystickAnalogConfig joy_cfg;
    float x = 0, y = 0;
    bool engaged = false;
    // Harp: the strings plucked, in the order they were played.
    std::vector<int> plucked;

    // Neutral settings by default: chords as written, no humanising, lead on
    // channel 3. With `factory`, everything as it leaves the factory but for
    // that channel, which tells the stick's notes from the chord's.
    explicit Player(PresetId preset, ProgressionMode mode = ProgressionMode::kMajor, bool factory = false) {
        g_test_time_us = 1000000;
        ctx.t = out.now = 1000;
        stub::joy_reset();
        app_state.sanitize();
        engine.begin();
        router.register_sink(&out);
        engine.set_router(&router);
        engine.set_note_ledger(&ledger);
        if (!factory) {
            app_state.settings().voice_leading = 0;
            app_state.settings().humanize_ms = 0;
        }
        app_state.settings().midi_channel = 0;
        app_state.settings().midi_channel_joy = 3;
        app_state.set_config(config::from_settings(app_state.settings()));
        apply_settings(app_state, engine, ble, usb);
        apply_progression_mode(engine, mode, app_state.settings());
        prod::begin(ui, ctx);
        select(preset);
        edit([mode](contract::Config& c) { c.scale = static_cast<uint8_t>(mode); });
        wait(50);
        out.clear();
        plucked.clear();
    }

    const contract::Config& cfg() const { return app_state.config(); }
    template <class F> bool edit(F&& change) {
        auto config = app_state.config();
        change(config);
        return commit_config(ctx, config);
    }
    bool select(PresetId id) {
        return edit([id](contract::Config& c) {
            c.active_preset = id;
            config::recall_preset(c.joy_families, id);
        });
    }
    void latch(bool on) {
        edit([on](contract::Config& c) { c.joy_families.chord.latch = c.joy_families.solo.latch = on; });
    }

    // One reading of the stick where it is, and the engine's passes since the
    // last one: main.cpp reads it every 10 ms and runs the engine every 2.
    void pass() {
        for (uint32_t i = 0; i < kPassMs; ++i) {
            g_test_time_us += 1000;
            out.now = ++ctx.t;
            esp_timer_fire_pending();
            if (i % 2) engine.loop();
        }
        const float deflection = std::hypot(x, y);
        engaged = deflection > (engaged ? kLetGo : kEngage);
        const float turn = std::atan2(y, x) / (3.14159265f / 4.0f);
        stub::joy_dir = engaged ? static_cast<int8_t>((static_cast<int>(std::lround(turn)) + 8) % 8) : -1;
        stub::joy_x = static_cast<int16_t>(std::lround(x * 1850));
        stub::joy_y = static_cast<int16_t>(std::lround(-y * 1850));
        const auto rang = js.harp.ring_until;
        process_joystick(ctx, joystick, joy_cfg);
        note_plucks(rang);
        service_joystick_ticks(ctx, 0);
    }
    void note_plucks(const std::array<uint32_t, HarpState::kStrings>& before) {
        std::vector<int> now;
        for (int i = 0; i < HarpState::kStrings; ++i) if (js.harp.ring_until[i] != before[i]) now.push_back(i);
        std::sort(now.begin(), now.end(), [&](int a, int b) { return js.harp.ring_until[a] < js.harp.ring_until[b]; });
        plucked.insert(plucked.end(), now.begin(), now.end());
    }
    void wait(uint32_t ms) { for (uint32_t t = 0; t < ms; t += kPassMs) pass(); }
    // Moves the stick there in a straight line.
    void to(float tx, float ty, uint32_t ms) {
        const int passes = std::max<int>(1, static_cast<int>(ms / kPassMs));
        const float fx = x, fy = y;
        for (int i = 1; i <= passes; ++i) {
            x = fx + (tx - fx) * i / passes;
            y = fy + (ty - fy) * i / passes;
            pass();
        }
    }
    void push(int dir, uint32_t ms = 60) {
        const float a = dir * 3.14159265f / 4.0f;
        to(std::cos(a), std::sin(a), ms);
    }
    void let_go() { to(0, 0, 30); wait(20); }
    void flick(int dir) { push(dir, 40); let_go(); }

    // Keypad, 0-based like the matrix: keys 1-7 are the scale degrees.
    void key(uint8_t index, bool down) { prod::process_keypad_events(ctx, ui, {{index, down}}); }
    void hold_degree(int degree) { key(key_index(degree), true); pass(); }
    void release_degree(int degree) { key(key_index(degree), false); pass(); }
    static uint8_t key_index(int degree) { return static_cast<uint8_t>((degree - 1) / 3 * 4 + (degree - 1) % 3); }

    bool rings(int channel, int note) const { return out.sounding.count(channel << 8 | note) != 0; }
    // What sounds on `channel`, low to high.
    std::vector<int> ringing(int channel) const {
        std::vector<int> notes;
        for (const auto& n : out.sounding) if (n.first >> 8 == channel) notes.push_back(n.first & 0xFF);
        return notes;
    }
    std::vector<int> held_chord() const {
        const auto& chord = engine.sounding_chord();
        return {chord.begin(), chord.end()};
    }

    std::string quality() { return engine.modifier().quality_name(); }
    JoystickPreview screen() { return joystick_preview(ctx); }
};

}  // namespace joytest
