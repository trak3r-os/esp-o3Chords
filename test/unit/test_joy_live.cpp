// Tests: the presets that move the music by themselves — Harp, Morph, Pulse
// and Solo (app/joy_live.cpp) — played through a simulated stick, and that
// nothing they start outlives its reason. The "Sound" and "Session" suites
// listen to the MIDI that comes out.

#include "../framework.h"
#include "joy_player.h"

#include "app/morph.h"
#include "engine/pulse_player.h"

#include <set>

using namespace joytest;

static constexpr int8_t kE = 0, kNE = 1, kN = 2, kW = 4, kS = 6;

static std::set<int> pitch_classes(const std::vector<int>& notes) {
    std::set<int> out;
    for (int n : notes) out.insert(n % 12);
    return out;
}
static std::set<int> harp_pitch_classes(Player& p) {
    const auto s = p.screen();
    return pitch_classes(std::vector<int>(s.harp_notes, s.harp_notes + s.harp_count));
}
static const std::set<int> kCmaj{0, 4, 7}, kCmaj7{0, 4, 7, 11}, kCmin{0, 3, 7}, kG7{7, 11, 2, 5}, kFmaj{5, 9, 0};

static void external_clock(Player& p, uint8_t status) {
    p.engine.midi_clock().feed_byte(status, engine::ClockSource::kUsb);
}

// -- Harp ----------------------------------------------------------------------

static void test_harp_strings_are_the_chord_across_octaves() {
    Player p(PresetId::kHarp);
    p.hold_degree(5);
    const auto s = p.screen();
    ASSERT_GE(static_cast<int>(s.harp_count), 10);
    ASSERT_LE(static_cast<int>(s.harp_count), 12);
    ASSERT_GE(static_cast<int>(s.harp_notes[0]), 60);  // from the keypad's register up
    for (int i = 0; i < s.harp_count; ++i) {
        ASSERT_TRUE((std::set<int>{7, 11, 2}.count(s.harp_notes[i] % 12)) == 1);
        if (i) ASSERT_GT(s.harp_notes[i], s.harp_notes[i - 1]);
    }
}

static void test_harp_without_a_chord_plays_the_tonic_and_keeps_the_last_one() {
    Player p(PresetId::kHarp);
    ASSERT_TRUE(harp_pitch_classes(p) == kCmaj);
    p.hold_degree(4);
    p.release_degree(4);
    ASSERT_TRUE(harp_pitch_classes(p) == kFmaj);
}

static void test_harp_scale_source_strings_the_scale() {
    Player p(PresetId::kHarp);
    p.edit([](contract::Config& c) { c.joy_families.notes.source = NoteSource::kScale; });
    ASSERT_TRUE(harp_pitch_classes(p) == (std::set<int>{0, 2, 4, 5, 7, 9, 11}));
}

static void test_harp_sweep_plucks_every_string_in_order() {
    Player p(PresetId::kHarp);
    p.to(0, -1, 200);
    p.plucked.clear();
    p.to(0.1f, 0.95f, 160);  // 160 ms from bottom to top: a brisk strum
    const int count = p.screen().harp_count;
    ASSERT_EQ(static_cast<int>(p.plucked.size()), count - 1);  // the lowest already rings
    for (int i = 0; i < count - 1; ++i) ASSERT_EQ(p.plucked[i], i + 1);
    ASSERT_EQ(p.screen().harp_cursor, count - 1);
}

static void test_harp_sweep_back_down_plucks_downwards() {
    Player p(PresetId::kHarp);
    p.to(0, 1, 200);
    p.plucked.clear();
    p.to(0, -1, 600);
    const int count = p.screen().harp_count;
    ASSERT_EQ(static_cast<int>(p.plucked.size()), count - 1);
    for (int i = 0; i < count - 1; ++i) ASSERT_EQ(p.plucked[i], count - 2 - i);
}

// Faster than one pass can follow: the strings skipped between two samples
// still sound, in order, a few milliseconds apart.
static void test_harp_flick_across_is_a_strum_with_a_stagger() {
    Player p(PresetId::kHarp);
    p.to(0, -1, 200);
    p.wait(300);
    p.plucked.clear();
    p.to(0, 1, 30);
    const int count = p.screen().harp_count;
    ASSERT_EQ(static_cast<int>(p.plucked.size()), count - 1);
    for (int i = 0; i < count - 1; ++i) ASSERT_EQ(p.plucked[i], i + 1);
    for (int i = 2; i < count; ++i) {
        const auto gap = p.js.harp.ring_until[i] - p.js.harp.ring_until[i - 1];
        ASSERT_GE(static_cast<int>(gap), 1);
        ASSERT_LE(static_cast<int>(gap), 30);
    }
}

// However fast the hand moves, every string sounds once and in order.
static void test_harp_sweeps_of_any_speed_play_every_string_once() {
    for (const uint32_t ms : {30u, 60u, 100u, 150u, 200u, 250u, 300u, 400u, 600u, 1000u, 2000u}) {
        for (const float from : {-1.0f, 1.0f}) {
            Player p(PresetId::kHarp);
            p.to(0, from, 200);
            p.wait(300);
            p.plucked.clear();
            p.to(0, -from, ms);
            p.wait(100);
            const int count = p.screen().harp_count;
            ASSERT_EQ(static_cast<int>(p.plucked.size()), count - 1);
            for (int i = 0; i < count - 1; ++i) ASSERT_EQ(p.plucked[i], from < 0 ? i + 1 : count - 2 - i);
        }
    }
}

static void test_harp_both_halves_play_the_same_strings() {
    Player left(PresetId::kHarp), right(PresetId::kHarp);
    left.to(-0.7f, 0.6f, 100);
    right.to(0.7f, 0.6f, 100);
    ASSERT_GE(static_cast<int>(left.screen().harp_cursor), 0);
    ASSERT_EQ(left.screen().harp_cursor, right.screen().harp_cursor);
    ASSERT_TRUE(left.plucked == right.plucked);
}

static void test_harp_resting_stick_never_plucks_again() {
    Player p(PresetId::kHarp);
    const int count = p.screen().harp_count;
    // Every height, the edges between strings included, with an unsteady thumb.
    for (float y = 0.32f; y < 1.0f; y += 0.03f) {
        p.to(0.5f, y, 60);
        p.plucked.clear();
        for (int i = 0; i < 60; ++i) { p.y = y + (i % 2 ? 0.008f : -0.008f); p.pass(); }
        ASSERT_LE(static_cast<int>(p.plucked.size()), 1);
    }
    ASSERT_GT(count, 0);
}

static void test_harp_letting_go_is_silent() {
    for (const float y : {1.0f, 0.7f, -0.7f, -1.0f}) {
        Player p(PresetId::kHarp);
        p.to(0, y, 150);
        ASSERT_FALSE(p.plucked.empty());
        p.wait(200);
        p.plucked.clear();
        p.let_go();
        p.wait(300);
        ASSERT_TRUE(p.plucked.empty());
        ASSERT_EQ(p.screen().harp_cursor, -1);
    }
}

static void test_harp_plays_again_after_letting_go() {
    Player p(PresetId::kHarp);
    p.to(0, 1, 100);
    p.let_go();
    p.wait(200);
    p.plucked.clear();
    p.to(0, 1, 100);
    ASSERT_GE(static_cast<int>(p.plucked.size()), 4);
    ASSERT_EQ(p.plucked.back(), p.screen().harp_count - 1);
}

static void test_harp_strings_follow_the_chord_under_a_resting_stick() {
    Player p(PresetId::kHarp);
    p.hold_degree(1);
    p.to(0, 1, 100);
    p.wait(200);
    p.plucked.clear();
    p.hold_degree(4);
    p.wait(200);
    ASSERT_TRUE(p.plucked.empty());  // a new chord retunes, it does not pluck
    ASSERT_TRUE(harp_pitch_classes(p) == kFmaj);
    p.to(0, 0.4f, 300);
    ASSERT_FALSE(p.plucked.empty());
    for (int s : p.plucked) ASSERT_TRUE((std::set<int>{5, 9, 0}.count(p.js.harp.ring_note[s] % 12)) == 1);
}

static void test_harp_rings_about_four_note_lengths() {
    Player p(PresetId::kHarp);
    p.edit([](contract::Config& c) { c.solo_note_length_ms = 300; });
    p.to(0, 1, 60);
    ASSERT_NE(p.screen().harp_ringing, 0);
    p.let_go();
    p.wait(900);
    ASSERT_NE(p.screen().harp_ringing, 0);
    p.wait(400);
    ASSERT_EQ(p.screen().harp_ringing, 0);
}

static void test_harp_from_the_keypad_strums() {
    Player p(PresetId::kHarp);
    dispatch_keypad_joy_direction(p.ctx, kN);
    ASSERT_EQ(p.js.harp.cursor, p.screen().harp_count - 1);
    ASSERT_NE(p.screen().harp_ringing & (1 << (p.screen().harp_count - 1)), 0);
    dispatch_keypad_joy_direction(p.ctx, -1);
    ASSERT_EQ(p.js.harp.cursor, -1);
    dispatch_keypad_joy_direction(p.ctx, kS);
    ASSERT_EQ(p.js.harp.cursor, 0);
}

// -- Morph ---------------------------------------------------------------------

static void test_morph_applies_while_pushed_and_goes_back() {
    Player p(PresetId::kMorph);
    p.hold_degree(1);
    p.push(kN);
    ASSERT_STREQ(p.quality().c_str(), "maj7");
    p.push(kS);
    ASSERT_STREQ(p.quality().c_str(), "min");
    p.let_go();
    ASSERT_STREQ(p.quality().c_str(), "");
    ASSERT_TRUE(p.engine.held_active());
}

static void test_morph_prepares_the_next_chord_from_its_first_note() {
    Player p(PresetId::kMorph);
    p.push(kN);
    ASSERT_EQ(p.out.count('n'), 0);  // nothing held: nothing sounds yet
    p.hold_degree(5);
    ASSERT_TRUE(pitch_classes(p.out.notes()) == kG7);  // the V's own seventh, not I's
    p.out.clear();
    p.release_degree(5);
    p.hold_degree(1);
    ASSERT_TRUE(pitch_classes(p.out.notes()) == kCmaj7);
    p.let_go();
    p.release_degree(1);
    p.out.clear();
    p.hold_degree(1);
    ASSERT_TRUE(pitch_classes(p.out.notes()) == kCmaj);
}

static void test_morph_latch_stays_for_the_next_chords_until_cancelled() {
    Player p(PresetId::kMorph);
    p.latch(true);
    p.hold_degree(1);
    p.flick(kN);
    ASSERT_STREQ(p.quality().c_str(), "maj7");
    ASSERT_TRUE(p.js.latch_active);
    ASSERT_TRUE(p.screen().latched);
    ASSERT_EQ(p.screen().active_dir, kN);
    p.release_degree(1);
    p.out.clear();
    p.hold_degree(5);
    ASSERT_TRUE(pitch_classes(p.out.notes()) == kG7);

    p.flick(kS);                         // another direction replaces it
    ASSERT_STREQ(p.quality().c_str(), "min");
    p.flick(kS);                         // the same one cancels it
    ASSERT_STREQ(p.quality().c_str(), "");
    ASSERT_FALSE(p.js.latch_active);
    ASSERT_EQ(p.screen().active_dir, -1);
}

static void test_morph_cancelling_push_does_not_latch_again_while_held() {
    Player p(PresetId::kMorph);
    p.latch(true);
    p.hold_degree(1);
    p.flick(kN);
    p.push(kN);
    p.wait(500);
    ASSERT_STREQ(p.quality().c_str(), "");
    p.push(kNE, 30);  // wandering off before letting go is still that same push
    ASSERT_STREQ(p.quality().c_str(), "");
    p.let_go();
    ASSERT_FALSE(p.js.latch_active);
}

static void test_morph_switching_latch_off_lets_go_at_once() {
    Player p(PresetId::kMorph);
    p.latch(true);
    p.hold_degree(1);
    p.flick(kN);
    p.latch(false);  // the stick button
    p.pass();
    ASSERT_STREQ(p.quality().c_str(), "");
    ASSERT_FALSE(p.js.latch_active);
}

static void test_morph_leaves_an_armed_nothing_behind_on_preset_change() {
    Player p(PresetId::kMorph);
    p.latch(true);
    p.flick(kN);
    p.select(PresetId::kLead);
    ASSERT_STREQ(p.quality().c_str(), "");
    ASSERT_FALSE(p.js.latch_active);
    p.select(PresetId::kMorph);
    p.wait(50);
    ASSERT_STREQ(p.quality().c_str(), "");
}

static void test_morph_screen() {
    Player p(PresetId::kMorph);
    p.hold_degree(5);
    auto s = p.screen();
    ASSERT_STREQ(s.compass[kN], "7");
    ASSERT_STREQ(s.compass[kE], "sus4");
    ASSERT_STREQ(s.morph_from, "G");
    ASSERT_STREQ(s.morph_to, "G");
    p.push(kN);
    s = p.screen();
    ASSERT_STREQ(s.morph_to, "G7");
    ASSERT_EQ(s.active_dir, kN);
    ASSERT_FALSE(s.latched);
}

// -- Pulse ---------------------------------------------------------------------

static void test_pulse_runs_while_pushed() {
    Player p(PresetId::kPulse);
    p.push(kN);
    ASSERT_TRUE(p.engine.pulse_active());
    ASSERT_EQ(p.engine.pulse_direction(), kN);
    p.push(kE);
    ASSERT_EQ(p.engine.pulse_direction(), kE);
    p.let_go();
    ASSERT_FALSE(p.engine.pulse_active());
}

static void test_pulse_distance_is_loudness() {
    Player soft(PresetId::kPulse), hard(PresetId::kPulse);
    soft.to(0, 0.7f, 300);
    soft.wait(300);
    hard.to(0, 1, 300);
    hard.wait(300);
    ASSERT_GT(hard.js.pulse_velocity, soft.js.pulse_velocity + 15);
    ASSERT_GT(static_cast<int>(soft.js.pulse_velocity), 30);
    ASSERT_LE(static_cast<int>(hard.js.pulse_velocity), hard.app_state.settings().velocity);
    hard.to(0, 0.7f, 100);  // easing off makes it softer without stopping it
    hard.wait(300);
    ASSERT_NEAR(hard.js.pulse_velocity, soft.js.pulse_velocity, 3);
}

static void test_pulse_latch_keeps_going_and_the_same_push_ends_it() {
    Player p(PresetId::kPulse);
    p.latch(true);
    p.to(0, 1, 200);
    p.wait(200);
    const int loud = p.js.pulse_velocity;
    p.let_go();
    p.wait(500);
    ASSERT_TRUE(p.engine.pulse_active());
    ASSERT_EQ(static_cast<int>(p.js.pulse_velocity), loud);  // letting go does not fade it
    ASSERT_TRUE(p.js.latch_active);
    p.flick(kN);
    ASSERT_FALSE(p.engine.pulse_active());
    ASSERT_FALSE(p.js.latch_active);
}

static void test_pulse_survives_the_chord_key_and_follows_a_new_chord() {
    Player p(PresetId::kPulse);
    p.latch(true);
    p.hold_degree(1);
    p.flick(kN);
    const auto before = p.js.pulse_harmony;
    p.release_degree(1);
    ASSERT_TRUE(p.engine.pulse_active());
    p.hold_degree(4);
    ASSERT_TRUE(p.engine.pulse_active());
    ASSERT_NE(p.js.pulse_harmony, before);
}

static void test_pulse_screen_names_the_rhythms() {
    Player p(PresetId::kPulse);
    p.push(kW);
    const auto s = p.screen();
    for (uint8_t d = 0; d < 8; ++d) ASSERT_STREQ(s.compass[d], engine::pulse_pattern(d).name);
    ASSERT_EQ(s.active_dir, kW);
    ASSERT_STREQ(s.current, engine::pulse_pattern(kW).name);
}

// -- Solo ----------------------------------------------------------------------

static void test_solo_plays_while_pushed() {
    Player p(PresetId::kSolo);
    ASSERT_FALSE(p.engine.solo_active());
    p.push(kE);
    ASSERT_TRUE(p.engine.solo_active());
    p.let_go();
    ASSERT_FALSE(p.engine.solo_active());
}

static void test_solo_harmony_is_the_chord_under_the_hand() {
    Player p(PresetId::kSolo);
    p.hold_degree(5);
    p.push(kE);
    auto h = p.engine.solo().harmony();
    ASSERT_EQ(static_cast<int>(h.chord_count), 3);
    ASSERT_EQ(static_cast<int>(h.chord[0]), 7);  // root first
    ASSERT_EQ(static_cast<int>(h.chord[1]), 11);
    ASSERT_EQ(static_cast<int>(h.chord[2]), 2);
    ASSERT_EQ(static_cast<int>(h.scale_count), 7);
    ASSERT_EQ(static_cast<int>(h.scale[0]), 0);  // tonic first
    p.release_degree(5);
    p.hold_degree(2);
    ASSERT_EQ(static_cast<int>(p.engine.solo().harmony().chord[0]), 2);
}

static void test_solo_follows_a_key_and_scale_change() {
    Player p(PresetId::kSolo);
    p.push(kE);
    p.edit([](contract::Config& c) { c.key = 2; });
    p.pass();
    ASSERT_EQ(static_cast<int>(p.engine.solo().harmony().scale[0]), 2);
    p.edit([](contract::Config& c) { c.scale = static_cast<uint8_t>(ProgressionMode::kNaturalMinor); });
    p.pass();
    ASSERT_EQ(static_cast<int>(p.engine.solo().harmony().scale[2]), 5);
    ASSERT_TRUE(p.engine.solo_active());
}

static void test_solo_latch_push_steers_and_flick_stops() {
    Player p(PresetId::kSolo);
    p.latch(true);
    p.flick(kE);
    p.wait(300);
    ASSERT_TRUE(p.engine.solo_active());
    ASSERT_TRUE(p.js.latch_active);
    p.push(kN);
    p.wait(500);  // steering: longer than a flick
    p.let_go();
    p.wait(100);
    ASSERT_TRUE(p.engine.solo_active());
    p.flick(kN);
    p.wait(50);
    ASSERT_FALSE(p.engine.solo_active());
    ASSERT_FALSE(p.js.latch_active);
}

static void test_solo_screen() {
    Player p(PresetId::kSolo);
    p.edit([](contract::Config& c) {
        c.joy_families.solo.style = SoloStyle::kBebop;
        c.joy_families.solo.speed = SoloSpeed::kSixteenth;
    });
    const auto s = p.screen();
    ASSERT_STREQ(s.solo_style, "Bebop");
    ASSERT_STREQ(s.solo_speed, "1/16");
    ASSERT_FALSE(s.latched);
}

// -- Clean-up --------------------------------------------------------------------

static bool anything_live(Player& p) {
    return p.engine.pulse_active() || p.engine.solo_active() || p.js.latch_active || p.js.latched_dir >= 0 ||
           p.js.pulse_running || p.js.solo_running || p.js.morph_applied || !p.quality().empty();
}

// Colors and Discover arm a quality for the next chord on purpose.
static bool anything_live_but_armed(Player& p) {
    return p.engine.pulse_active() || p.engine.solo_active() || p.js.latch_active || p.js.morph_applied;
}

static void start_latched(Player& p) {
    p.latch(true);
    p.hold_degree(1);
    p.flick(kN);
    p.wait(50);
    ASSERT_TRUE(anything_live(p));
}

static const PresetId kLatching[] = {PresetId::kMorph, PresetId::kPulse, PresetId::kSolo};

static void test_changing_preset_ends_everything_latched() {
    for (const auto from : kLatching) {
        for (int to = 0; to < static_cast<int>(PresetId::kCount); ++to) {
            if (static_cast<PresetId>(to) == from) continue;
            Player p(from);
            start_latched(p);
            p.select(static_cast<PresetId>(to));
            p.wait(50);
            ASSERT_FALSE(anything_live(p));
        }
    }
}

static void test_panic_ends_everything_latched() {
    for (const auto preset : kLatching) {
        Player p(preset);
        start_latched(p);
        prod::panic(p.ctx);
        p.wait(50);
        ASSERT_FALSE(anything_live(p));
        ASSERT_TRUE(p.out.sounding.empty());
    }
}

static void test_calibration_reset_ends_everything_latched() {
    for (const auto preset : kLatching) {
        Player p(preset);
        start_latched(p);
        reset_joystick_gesture_state(p.ctx);
        ASSERT_FALSE(anything_live(p));
        // ...and the first push afterwards works.
        p.wait(20);
        p.push(kN);
        ASSERT_TRUE(anything_live(p));
    }
}

static void test_a_stick_held_through_panic_waits_for_the_centre() {
    for (const auto preset : kLatching) {
        Player p(preset);
        p.push(kN);
        prod::panic(p.ctx);
        p.wait(200);
        ASSERT_FALSE(anything_live(p));
        p.let_go();
        p.push(kN);
        ASSERT_TRUE(anything_live(p));
    }
    Player harp(PresetId::kHarp);
    harp.to(0, 1, 100);
    prod::panic(harp.ctx);
    harp.plucked.clear();
    harp.to(0, 0.5f, 200);
    ASSERT_TRUE(harp.plucked.empty());
}

static void test_external_stop_ends_the_rhythm_but_not_a_latched_morph() {
    for (const auto preset : kLatching) {
        Player p(preset);
        p.engine.midi_clock().set_mode(engine::ClockMode::kAuto);
        external_clock(p, 0xFA);
        for (int i = 0; i < 30; ++i) { external_clock(p, 0xF8); p.wait(20); }
        ASSERT_TRUE(p.engine.midi_clock().snapshot().running);
        start_latched(p);
        external_clock(p, 0xFC);
        p.wait(50);
        ASSERT_FALSE(p.engine.pulse_active());
        ASSERT_FALSE(p.engine.solo_active());
        ASSERT_EQ(p.js.latch_active, preset == PresetId::kMorph);
    }
}

static void test_key_and_scale_changes_leave_nothing_wrong_behind() {
    Player p(PresetId::kMorph);
    p.latch(true);
    p.hold_degree(1);
    p.flick(kN);
    p.edit([](contract::Config& c) { c.scale = static_cast<uint8_t>(ProgressionMode::kNaturalMinor); });
    p.pass();
    ASSERT_STREQ(p.quality().c_str(), "min7");  // the latched direction means the new scale's seventh
    p.flick(kN);
    ASSERT_STREQ(p.quality().c_str(), "");
}

static void test_keypad_as_joystick_drives_the_live_presets() {
    for (const auto preset : kLatching) {
        Player p(preset);
        p.edit([](contract::Config& c) { c.joystick.keypad_as_joy = true; });
        p.key(9 - 8, true);  // key 2: up
        p.pass();
        ASSERT_TRUE(anything_live(p));
        p.key(9 - 8, false);
        p.pass();
        ASSERT_FALSE(anything_live(p));
    }
}

static void test_switching_keypad_as_joystick_off_ends_the_key_gesture() {
    for (const auto preset : kLatching) {
        Player p(preset);
        p.edit([](contract::Config& c) { c.joystick.keypad_as_joy = true; });
        p.key(1, true);
        p.pass();
        p.edit([](contract::Config& c) { c.joystick.keypad_as_joy = false; });
        p.pass();
        ASSERT_FALSE(anything_live(p));
        p.key(1, false);
        p.pass();
        ASSERT_FALSE(anything_live(p));
    }
}

// -- Sound -------------------------------------------------------------------------

static void test_sound_harp_strum_is_ordered_staggered_and_ends() {
    Player p(PresetId::kHarp);
    p.edit([](contract::Config& c) { c.solo_note_length_ms = 200; });
    p.to(0, -1, 100);
    p.wait(1500);
    p.out.clear();
    p.to(0, 1, 30);
    p.wait(250);
    const auto notes = p.out.notes();
    ASSERT_EQ(static_cast<int>(notes.size()), p.screen().harp_count - 1);
    for (size_t i = 1; i < notes.size(); ++i) ASSERT_GT(notes[i], notes[i - 1]);
    uint32_t first = 0, last = 0;
    for (const auto& m : p.out.msgs) if (m.type == 'n') { if (!first) first = m.t; last = m.t; ASSERT_EQ(m.ch, 3); }
    ASSERT_GE(static_cast<int>(last - first), 30);   // a strum, not a block chord
    ASSERT_LE(static_cast<int>(last - first), 200);
    ASSERT_GE(static_cast<int>(p.out.sounding.size()), 8);  // strings ring over each other
    p.wait(1500);
    ASSERT_TRUE(p.out.sounding.empty());
}

static void test_sound_harp_faster_sweeps_are_louder() {
    Player slow(PresetId::kHarp), fast(PresetId::kHarp);
    slow.to(0, 1, 900);
    slow.wait(200);
    fast.to(0, 1, 50);
    fast.wait(200);
    ASSERT_GT(fast.out.last_velocity(), slow.out.last_velocity() + 20);
}

static void test_sound_morph_moves_only_the_notes_that_differ() {
    Player p(PresetId::kMorph);
    p.hold_degree(1);
    p.wait(100);
    p.out.clear();
    p.push(kS);  // C to Cm: the E moves, C and G ring on
    p.wait(50);
    ASSERT_TRUE(pitch_classes(p.out.notes()) == (std::set<int>{3}));
    std::vector<int> ringing;
    for (const auto& n : p.out.sounding) ringing.push_back(n.first & 0xFF);
    ASSERT_TRUE(pitch_classes(ringing) == kCmin);
    p.let_go();
    p.wait(50);
    ringing.clear();
    for (const auto& n : p.out.sounding) ringing.push_back(n.first & 0xFF);
    ASSERT_TRUE(pitch_classes(ringing) == kCmaj);
    p.release_degree(1);
    p.wait(50);
    ASSERT_TRUE(p.out.sounding.empty());
}

static void test_sound_pulse_repeats_the_chord_and_changes_harmony() {
    Player p(PresetId::kPulse);
    p.latch(true);
    p.hold_degree(1);
    p.wait(50);
    p.out.clear();
    p.flick(kN);
    p.wait(2000);
    ASSERT_GE(p.out.count('n'), 6);
    ASSERT_TRUE(pitch_classes(p.out.notes()) == kCmaj);
    p.hold_degree(4);
    p.release_degree(1);
    p.wait(100);
    p.out.clear();
    p.wait(2000);
    ASSERT_GE(p.out.count('n'), 6);
    ASSERT_TRUE(pitch_classes(p.out.notes()) == (std::set<int>{5, 9, 0}));
    p.release_degree(4);
    p.flick(kN);
    p.wait(1500);
    ASSERT_TRUE(p.out.sounding.empty());
}

static void test_sound_pulse_without_a_chord_plays_the_first_degree() {
    Player p(PresetId::kPulse);
    p.push(kN);
    p.wait(1000);
    ASSERT_TRUE(pitch_classes(p.out.notes()) == kCmaj);
    p.let_go();
    p.wait(1500);
    ASSERT_TRUE(p.out.sounding.empty());
}

static void test_sound_solo_plays_the_scale_on_the_lead_channel_and_ends() {
    Player p(PresetId::kSolo);
    p.hold_degree(1);
    p.wait(50);
    p.out.clear();
    p.push(kE);
    p.wait(3000);
    int lead = 0;
    for (const auto& m : p.out.msgs) if (m.type == 'n' && m.ch == 3) ++lead;
    ASSERT_GE(lead, 8);
    ASSERT_GT(static_cast<int>(p.screen().solo_trail_count), 0);
    p.let_go();
    p.release_degree(1);
    p.wait(2000);
    ASSERT_TRUE(p.out.sounding.empty());
}

static void test_sound_nothing_rings_after_a_preset_change() {
    for (const auto preset : {PresetId::kHarp, PresetId::kPulse, PresetId::kSolo, PresetId::kMorph}) {
        Player p(preset);
        p.latch(true);
        p.push(kN);
        p.wait(200);
        p.select(PresetId::kLead);
        p.wait(100);
        ASSERT_TRUE(p.out.sounding.empty());
    }
}

static void test_sound_harp_channel_row() {
    Player p(PresetId::kHarp);
    p.edit([](contract::Config& c) {
        c.joy_families.notes.channel = NoteChannel::kChord;
        c.solo_note_length_ms = 100;
    });
    p.hold_degree(1);
    p.wait(50);
    p.out.clear();
    p.to(0, -1, 100);  // down to C4, which the held chord is playing too
    p.wait(100);
    ASSERT_GE(p.out.count('n'), 4);
    for (const auto& m : p.out.msgs) if (m.type == 'n') ASSERT_EQ(static_cast<int>(m.ch), 0);
    p.wait(1000);
    ASSERT_TRUE(p.ringing(0) == (std::vector<int>{60, 64, 67}));  // the strings ended, the chord did not
    p.release_degree(1);
    p.wait(50);
    ASSERT_TRUE(p.out.sounding.empty());
}

static int median(std::vector<int> v) {
    std::sort(v.begin(), v.end());
    return v.empty() ? 0 : v[v.size() / 2];
}

// The factory registers: what the stick plays lies above what the keys play.
static void test_sound_registers_sit_above_the_chords() {
    for (const auto preset : {PresetId::kSolo, PresetId::kHarp}) {
        for (const int degree : {1, 4, 5, 6}) {
            Player p(preset, ProgressionMode::kMajor, true);
            p.hold_degree(degree);
            p.wait(50);
            const int top = p.ringing(0).back();
            p.push(kNE);
            p.wait(preset == PresetId::kSolo ? 6000 : 100);
            const auto notes = p.out.notes(3);
            ASSERT_FALSE(notes.empty());
            ASSERT_GT(median(notes), top);
            ASSERT_LE(*std::max_element(notes.begin(), notes.end()), 103);
        }
    }
}

static void test_sound_the_lightest_push_is_heard() {
    for (const auto preset : {PresetId::kPulse, PresetId::kSolo}) {
        const uint8_t channel = preset == PresetId::kPulse ? 0 : 3;
        std::vector<int> loudness[2];
        for (const int full : {0, 1}) {
            Player p(preset, ProgressionMode::kMajor, true);
            p.to(0, full ? 1.0f : 0.66f, 200);
            p.wait(500);
            p.out.clear();
            p.wait(4000);
            for (const auto& m : p.out.msgs) if (m.type == 'n' && m.ch == channel) loudness[full].push_back(m.b);
        }
        ASSERT_GE(median(loudness[0]), 60);
        ASSERT_GE(median(loudness[1]), median(loudness[0]) + 15);
    }
}

// -- Sessions: a few bars at 120 BPM -------------------------------------------------

static constexpr uint32_t kBarMs = 2000;

// With the lead on its own channel, and with everything on channel 1 as the
// instrument leaves the factory, where the stick's notes meet the chord's.
static Player& on_channel(Player& p, int lead) {
    p.edit([lead](contract::Config& c) { c.lead_channel = static_cast<uint8_t>(lead); });
    p.wait(20);
    p.out.clear();
    return p;
}

static void test_session_harp() {
    for (const int lead : {3, 0}) {
        Player p(PresetId::kHarp);
        on_channel(p, lead);
        p.hold_degree(1);
        for (int beat = 0; beat < 8; ++beat) p.to(0.3f, beat % 2 ? -0.95f : 0.95f, 500);
        const auto c_strings = p.out.notes(lead);
        ASSERT_GE(static_cast<int>(c_strings.size()), 60);
        ASSERT_TRUE(pitch_classes(c_strings) == kCmaj);
        if (lead) ASSERT_EQ(static_cast<int>(p.out.notes(0).size()), 3);  // the chord was struck once and rings
        for (const int n : {60, 64, 67}) ASSERT_TRUE(p.rings(0, n));

        p.hold_degree(4);
        p.release_degree(1);
        p.wait(20);
        p.out.clear();
        p.to(0.3f, 0.95f, 500);
        p.to(0.3f, -0.95f, 500);
        ASSERT_TRUE(pitch_classes(p.out.notes(lead)) == kFmaj);
        const auto held = p.held_chord();
        p.select(PresetId::kLead);
        p.wait(20);
        ASSERT_TRUE(p.ringing(0) == held);  // the strings stop, the chord under the finger does not
        if (lead) ASSERT_TRUE(p.ringing(lead).empty());
        p.let_go();
        p.release_degree(4);
        p.wait(100);
        ASSERT_TRUE(p.out.sounding.empty());
    }
}

static void test_session_morph() {
    Player p(PresetId::kMorph);
    p.hold_degree(1);
    p.wait(kBarMs);
    p.out.clear();
    p.push(kN);
    p.wait(kBarMs);
    ASSERT_TRUE(p.out.notes() == std::vector<int>{71});  // only the seventh is struck
    p.let_go();
    p.wait(100);
    ASSERT_TRUE(p.ringing(0) == (std::vector<int>{60, 64, 67}));
    ASSERT_TRUE(p.out.notes() == std::vector<int>{71});  // and going back strikes nothing

    p.latch(true);
    p.flick(kN);
    p.wait(kBarMs);
    ASSERT_TRUE(p.ringing(0) == (std::vector<int>{60, 64, 67, 71}));
    p.out.clear();
    p.hold_degree(5);
    p.release_degree(1);
    p.wait(kBarMs);
    ASSERT_TRUE(pitch_classes(p.out.notes()) == kG7);
    ASSERT_EQ(p.out.count('n'), 4);
    ASSERT_TRUE(pitch_classes(p.ringing(0)) == kG7);

    p.out.clear();
    p.select(PresetId::kBass);
    p.wait(100);
    ASSERT_EQ(p.out.count('n'), 0);
    ASSERT_TRUE(pitch_classes(p.ringing(0)) == (std::set<int>{7, 11, 2}));  // the chord as written
    for (const auto& m : p.out.msgs) ASSERT_TRUE(m.type != 'n' || m.ch == 0);
    p.release_degree(5);
    p.wait(100);
    ASSERT_TRUE(p.out.sounding.empty());
}

static void test_session_pulse() {
    Player p(PresetId::kPulse);
    p.latch(true);
    p.hold_degree(1);
    p.wait(730);  // the push comes off the beat
    p.out.clear();
    p.flick(kN);
    p.wait(2 * kBarMs);
    auto hits = p.out.onsets(0);
    ASSERT_GE(static_cast<int>(hits.size()), 8);
    for (size_t i = 1; i < hits.size(); ++i) ASSERT_NEAR(static_cast<int>(hits[i] - hits[i - 1]), 500, 3);
    ASSERT_TRUE(pitch_classes(p.out.notes()) == kCmaj);
    ASSERT_EQ(p.out.count('n'), 3 * static_cast<int>(hits.size()));
    const uint32_t beat = hits.back();

    // A new chord between two beats changes the harmony and leaves the beat alone.
    p.wait(230);
    p.out.clear();
    p.hold_degree(4);
    p.release_degree(1);
    p.wait(2 * kBarMs);
    hits = p.out.onsets(0);
    ASSERT_GE(static_cast<int>(hits.size()), 7);
    for (const auto t : hits) {
        const int phase = static_cast<int>((t - beat) % 500);
        ASSERT_LE(std::min(phase, 500 - phase), 5);
    }
    ASSERT_TRUE(pitch_classes(p.out.notes()) == kFmaj);
    ASSERT_TRUE(p.out.notes(3).empty());

    p.select(PresetId::kSolo);
    p.wait(1000);
    ASSERT_TRUE(pitch_classes(p.ringing(0)) == kFmaj);  // back to a held chord
    p.out.clear();
    p.wait(kBarMs);
    ASSERT_EQ(p.out.count('n'), 0);
    p.release_degree(4);
    p.wait(100);
    ASSERT_TRUE(p.out.sounding.empty());
}

static void test_session_solo() {
    const std::set<int> c_major{0, 2, 4, 5, 7, 9, 11};
    for (const int lead : {3, 0}) {
        Player p(PresetId::kSolo);
        on_channel(p, lead);
        p.latch(true);
        p.hold_degree(1);
        p.wait(50);
        const auto chord = p.held_chord();
        p.out.clear();
        p.flick(kNE);  // hands free from here on
        for (int bar = 0; bar < 4; ++bar) {
            if (bar == 2) p.push(kE);  // steering
            for (uint32_t t = 0; t < kBarMs; t += Player::kPassMs) {
                p.pass();
                for (const int n : chord) ASSERT_TRUE(p.rings(0, n));
                if (lead) ASSERT_LE(static_cast<int>(p.ringing(lead).size()), 2);  // one voice, legato
            }
            if (bar == 2) p.let_go();
        }
        const auto line = p.out.notes(lead);
        ASSERT_GE(static_cast<int>(line.size()), 16);
        for (const int n : line) ASSERT_EQ(static_cast<int>(c_major.count(n % 12)), 1);  // Melodic stays in key
        if (lead) ASSERT_TRUE(p.out.notes(0).empty());  // the chord is not touched

        p.hold_degree(4);
        p.release_degree(1);
        p.wait(kBarMs);
        ASSERT_TRUE(p.engine.solo_active());
        ASSERT_TRUE(pitch_classes(p.held_chord()) == kFmaj);
        const auto held = p.held_chord();
        p.select(PresetId::kMorph);
        p.wait(50);
        ASSERT_TRUE(p.ringing(0) == held);
        if (lead) ASSERT_TRUE(p.ringing(lead).empty());
        p.release_degree(4);
        p.wait(100);
        ASSERT_TRUE(p.out.sounding.empty());
    }
}

// Every preset into every other, played carelessly, with factory settings.
static void test_session_nothing_hangs_whatever_is_played() {
    uint32_t seed = 1;
    const auto roll = [&seed](uint32_t sides) {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 16) % sides;
    };
    for (int from = 0; from < static_cast<int>(PresetId::kCount); ++from) {
        for (int to = 0; to < static_cast<int>(PresetId::kCount); ++to) {
            Player p(static_cast<PresetId>(from), ProgressionMode::kMajor, true);
            on_channel(p, roll(2) ? 3 : 0);
            int held = 0;
            const auto play = [&] {
                for (int i = 0; i < 8; ++i) {
                    const int degree = 1 + static_cast<int>(roll(7));
                    switch (roll(6)) {
                        case 0: p.latch(roll(2) != 0); break;
                        case 1: p.flick(static_cast<int>(roll(8))); break;
                        case 2: p.let_go(); break;
                        case 3:
                            p.hold_degree(degree);
                            if (held && held != degree) p.release_degree(held);
                            held = degree;
                            break;
                        default: p.push(static_cast<int>(roll(8)), 20 + roll(200)); break;
                    }
                    p.wait(roll(300));
                }
            };
            play();
            p.select(static_cast<PresetId>(to));
            play();
            // Let go of everything, and end latches the way a player does.
            p.let_go();
            if (held) p.release_degree(held);
            p.latch(false);
            for (int d = 0; d < 8; ++d) if (p.js.drone_active_mask >> d & 1) p.flick(d);
            p.wait(1500);
            if (!p.out.sounding.empty())
                fprintf(stderr, "  preset %d, then %d: %d notes hang, the first %d\n", from, to,
                        static_cast<int>(p.out.sounding.size()), p.out.sounding.begin()->first);
            ASSERT_TRUE(p.out.sounding.empty());
            ASSERT_FALSE(anything_live_but_armed(p));
            if (!p.out.bends.empty()) ASSERT_EQ(p.out.bends.back(), 0);
        }
    }
}

int main() {
    TEST_SUITE("Harp — the stick on the strings");
    RUN_TEST(test_harp_strings_are_the_chord_across_octaves);
    RUN_TEST(test_harp_without_a_chord_plays_the_tonic_and_keeps_the_last_one);
    RUN_TEST(test_harp_scale_source_strings_the_scale);
    RUN_TEST(test_harp_sweep_plucks_every_string_in_order);
    RUN_TEST(test_harp_sweep_back_down_plucks_downwards);
    RUN_TEST(test_harp_flick_across_is_a_strum_with_a_stagger);
    RUN_TEST(test_harp_sweeps_of_any_speed_play_every_string_once);
    RUN_TEST(test_harp_both_halves_play_the_same_strings);
    RUN_TEST(test_harp_resting_stick_never_plucks_again);
    RUN_TEST(test_harp_letting_go_is_silent);
    RUN_TEST(test_harp_plays_again_after_letting_go);
    RUN_TEST(test_harp_strings_follow_the_chord_under_a_resting_stick);
    RUN_TEST(test_harp_rings_about_four_note_lengths);
    RUN_TEST(test_harp_from_the_keypad_strums);

    TEST_SUITE("Morph — the chord under the stick");
    RUN_TEST(test_morph_applies_while_pushed_and_goes_back);
    RUN_TEST(test_morph_prepares_the_next_chord_from_its_first_note);
    RUN_TEST(test_morph_latch_stays_for_the_next_chords_until_cancelled);
    RUN_TEST(test_morph_cancelling_push_does_not_latch_again_while_held);
    RUN_TEST(test_morph_switching_latch_off_lets_go_at_once);
    RUN_TEST(test_morph_leaves_an_armed_nothing_behind_on_preset_change);
    RUN_TEST(test_morph_screen);

    TEST_SUITE("Pulse — the chord in rhythm");
    RUN_TEST(test_pulse_runs_while_pushed);
    RUN_TEST(test_pulse_distance_is_loudness);
    RUN_TEST(test_pulse_latch_keeps_going_and_the_same_push_ends_it);
    RUN_TEST(test_pulse_survives_the_chord_key_and_follows_a_new_chord);
    RUN_TEST(test_pulse_screen_names_the_rhythms);

    TEST_SUITE("Solo — steering the improviser");
    RUN_TEST(test_solo_plays_while_pushed);
    RUN_TEST(test_solo_harmony_is_the_chord_under_the_hand);
    RUN_TEST(test_solo_follows_a_key_and_scale_change);
    RUN_TEST(test_solo_latch_push_steers_and_flick_stops);
    RUN_TEST(test_solo_screen);

    TEST_SUITE("Clean-up — nothing outlives its reason");
    RUN_TEST(test_changing_preset_ends_everything_latched);
    RUN_TEST(test_panic_ends_everything_latched);
    RUN_TEST(test_calibration_reset_ends_everything_latched);
    RUN_TEST(test_a_stick_held_through_panic_waits_for_the_centre);
    RUN_TEST(test_external_stop_ends_the_rhythm_but_not_a_latched_morph);
    RUN_TEST(test_key_and_scale_changes_leave_nothing_wrong_behind);
    RUN_TEST(test_keypad_as_joystick_drives_the_live_presets);
    RUN_TEST(test_switching_keypad_as_joystick_off_ends_the_key_gesture);

    TEST_SUITE("Sound — what comes out");
    RUN_TEST(test_sound_harp_strum_is_ordered_staggered_and_ends);
    RUN_TEST(test_sound_harp_faster_sweeps_are_louder);
    RUN_TEST(test_sound_morph_moves_only_the_notes_that_differ);
    RUN_TEST(test_sound_pulse_repeats_the_chord_and_changes_harmony);
    RUN_TEST(test_sound_pulse_without_a_chord_plays_the_first_degree);
    RUN_TEST(test_sound_solo_plays_the_scale_on_the_lead_channel_and_ends);
    RUN_TEST(test_sound_nothing_rings_after_a_preset_change);
    RUN_TEST(test_sound_harp_channel_row);
    RUN_TEST(test_sound_registers_sit_above_the_chords);
    RUN_TEST(test_sound_the_lightest_push_is_heard);

    TEST_SUITE("Session — a few bars with each preset");
    RUN_TEST(test_session_harp);
    RUN_TEST(test_session_morph);
    RUN_TEST(test_session_pulse);
    RUN_TEST(test_session_solo);
    RUN_TEST(test_session_nothing_hangs_whatever_is_played);

    test_print_result();
    return (g_fail > 0) ? 1 : 0;
}
