// Tests: how the note, chord and controller presets feel under a real thumb —
// strikes of different strength, thumbs that wander off the axis, sticks that
// tremble at a border — and what a preset leaves behind when it is left.

#include "../framework.h"
#include "joy_player.h"

#include <set>

using namespace joytest;

static constexpr int kE = 0, kNE = 1, kN = 2, kNW = 3;

// -- Lead ------------------------------------------------------------------------

static int strike(uint32_t ms, uint8_t solo_velocity = 100) {
    Player p(PresetId::kLead);
    p.edit([=](contract::Config& c) { c.solo_velocity = solo_velocity; });
    p.push(kN, ms);
    return p.out.last_velocity();
}

static void test_lead_a_harder_push_is_louder() {
    const int gentle = strike(400), normal = strike(120), hard = strike(30);
    ASSERT_GT(normal, gentle + 10);
    ASSERT_GT(hard, normal + 10);
    ASSERT_GE(gentle, 30);
    ASSERT_GE(hard, 115);
}

static void test_lead_velocity_setting_scales_the_strike() {
    ASSERT_LT(strike(120, 60), strike(120, 100) - 20);
}

static void test_lead_one_push_is_one_note() {
    Player p(PresetId::kLead);
    p.push(kN);
    p.push(kNE);  // the thumb rolls to the diagonal and back
    p.push(kN);
    p.push(kNW);
    ASSERT_EQ(p.out.count('n'), 1);
    p.let_go();
    p.push(kN);
    ASSERT_EQ(p.out.count('n'), 2);
}

static void test_lead_rolling_sideways_does_not_touch_the_velocity() {
    Player p(PresetId::kLead);
    const int before = p.cfg().solo_velocity;
    p.push(kN);
    p.push(kNE);
    p.push(kE);
    ASSERT_EQ(static_cast<int>(p.cfg().solo_velocity), before);
    p.let_go();
    p.push(kE);
    ASSERT_NE(static_cast<int>(p.cfg().solo_velocity), before);
}

// -- Drone -----------------------------------------------------------------------

static void test_drone_rolling_to_a_neighbour_latches_one_chord() {
    Player p(PresetId::kDrone);
    p.push(kN);
    p.push(kNE);
    p.push(kE);
    p.let_go();
    int latched = 0;
    for (int d = 0; d < 8; ++d) latched += p.js.drone_active_mask >> d & 1;
    ASSERT_EQ(latched, 1);
    ASSERT_TRUE(p.screen().latched);
    p.flick(kN);
    ASSERT_EQ(static_cast<int>(p.js.drone_active_mask), 0);
    ASSERT_TRUE(p.out.sounding.empty());
}

static void test_drone_leaves_the_held_key_its_chord() {
    Player p(PresetId::kDrone);
    p.hold_degree(1);
    p.flick(kE);  // latches another degree
    p.release_degree(1);
    p.flick(kE);
    p.wait(50);
    ASSERT_TRUE(p.out.sounding.empty());
}

// -- Bend ------------------------------------------------------------------------

static void test_bend_does_not_flutter_between_two_chord_tones() {
    Player p(PresetId::kBend);
    p.hold_degree(1);
    // Up slowly with a trembling thumb: each chord tone is reached once.
    std::vector<int> steps;
    for (int i = 0; i < 400; ++i) {
        p.x = i / 400.0f + (i % 2 ? 0.01f : -0.01f);
        p.pass();
    }
    ASSERT_GE(static_cast<int>(p.out.bends.size()), 3);
    for (size_t i = 1; i < p.out.bends.size(); ++i) ASSERT_GT(p.out.bends[i], p.out.bends[i - 1]);
}

static void test_bend_returns_to_the_written_pitch() {
    Player p(PresetId::kBend);
    p.hold_degree(1);
    p.to(1, 0, 100);
    ASSERT_NE(p.out.bends.back(), 0);
    p.let_go();
    ASSERT_EQ(p.out.bends.back(), 0);
}

static void test_bend_removed_from_its_axis_returns_the_pitch() {
    Player p(PresetId::kBend);
    p.to(1, 0, 100);
    ASSERT_NE(p.out.bends.back(), 0);
    p.edit([](contract::Config& c) {
        c.joy_families.cont.x_target = ContTarget::kCc;
        c.joy_families.cont.y_target = ContTarget::kCc;
    });
    ASSERT_EQ(p.out.bends.back(), 0);
}

static void test_bend_range_reaches_the_synth() {
    Player p(PresetId::kLead);
    p.select(PresetId::kBend);
    ASSERT_EQ(p.out.last_cc(6), 12);  // RPN 0 data entry: semitones
    p.out.clear();
    p.edit([](contract::Config& c) { c.bend_range_semitones = 2; });
    ASSERT_EQ(p.out.last_cc(6), 2);
    std::set<int> channels;
    for (const auto& m : p.out.msgs) if (m.type == 'c' && m.a == 6) channels.insert(m.ch);
    ASSERT_TRUE(channels == (std::set<int>{0, 3}));
}

// -- Macro -----------------------------------------------------------------------

static void test_macro_sends_nothing_until_the_stick_moves() {
    Player p(PresetId::kLead);
    p.select(PresetId::kMacro);
    p.wait(200);
    ASSERT_EQ(p.out.count('c'), 0);
    p.to(0, 1, 100);
    ASSERT_EQ(p.out.last_cc(11), 127);
    ASSERT_EQ(p.out.last_cc(1), -1);  // X never left the centre
}

static void test_macro_puts_controllers_back_when_left() {
    Player p(PresetId::kMacro);
    p.to(0.7f, -0.7f, 100);
    p.select(PresetId::kLead);
    ASSERT_EQ(p.out.last_cc(1), 0);     // modulation off
    ASSERT_EQ(p.out.last_cc(11), 127);  // expression open
    p.out.clear();
    p.select(PresetId::kMacro);
    p.let_go();
    p.select(PresetId::kLead);
    ASSERT_EQ(p.out.count('c'), 0);     // untouched: nothing to put back
}

static void test_panic_puts_macro_controllers_back() {
    Player p(PresetId::kMacro);
    p.to(0.7f, -0.7f, 100);
    p.let_go();
    p.to(0.7f, -0.7f, 100);
    app::prod::panic(p.ctx);
    ASSERT_EQ(p.out.last_cc(1), 0);     // modulation off
    ASSERT_EQ(p.out.last_cc(11), 127);  // expression open
}

static void test_macro_changing_the_controller_puts_the_old_one_back() {
    Player p(PresetId::kMacro);
    p.to(1, 0, 100);
    p.edit([](contract::Config& c) { c.joy_families.cont.x_cc = 74; });
    ASSERT_EQ(p.out.last_cc(1), 0);
    p.pass();
    ASSERT_EQ(p.out.last_cc(74), 127);
}

static void test_macro_aftertouch_is_silent_at_rest() {
    Player p(PresetId::kMacro);
    p.edit([](contract::Config& c) { c.joy_families.cont.x_target = ContTarget::kAftertouch; });
    p.wait(100);
    ASSERT_EQ(p.out.count('a'), 0);
    p.to(1, 0, 100);
    p.let_go();
    int last = -1, peak = 0;
    for (const auto& m : p.out.msgs) if (m.type == 'a') { last = m.a; peak = std::max<int>(peak, m.a); }
    ASSERT_EQ(peak, 127);
    ASSERT_EQ(last, 0);
}

// -- Keypad as joystick -----------------------------------------------------------

static void test_keypad_rolling_between_keys_keeps_the_second() {
    Player p(PresetId::kBass);
    p.edit([](contract::Config& c) { c.joystick.keypad_as_joy = true; });
    p.key(1, true);
    p.key(2, true);
    p.key(1, false);
    ASSERT_EQ(p.js.keypad_dir, 1);
    ASSERT_EQ(static_cast<int>(p.js.note_active_count), 1);
    p.key(2, false);
    ASSERT_EQ(p.js.keypad_dir, -1);
    ASSERT_TRUE(p.out.sounding.empty());
}

static void test_keypad_switching_over_with_a_key_down_leaves_nothing_on() {
    Player p(PresetId::kBass);
    p.hold_degree(1);
    p.wait(50);
    ASSERT_FALSE(p.out.sounding.empty());
    p.edit([](contract::Config& c) { c.joystick.keypad_as_joy = true; });
    p.key(0, false);
    p.wait(50);
    ASSERT_TRUE(p.out.sounding.empty());
    ASSERT_FALSE(p.nav.holding);

    p.key(1, true);
    p.pass();
    ASSERT_FALSE(p.out.sounding.empty());
    p.edit([](contract::Config& c) { c.joystick.keypad_as_joy = false; });
    p.key(1, false);
    p.wait(50);
    ASSERT_TRUE(p.out.sounding.empty());
    ASSERT_EQ(p.js.keypad_dir, -1);
}

static void test_first_push_after_a_reset_counts() {
    Player p(PresetId::kLead);
    p.hold_degree(1);
    reset_joystick_gesture_state(p.ctx);  // e.g. the calibration screen opened
    p.wait(30);
    p.out.clear();
    p.push(kN);
    ASSERT_EQ(p.out.count('n'), 1);
}

int main() {
    TEST_SUITE("Lead");
    RUN_TEST(test_lead_a_harder_push_is_louder);
    RUN_TEST(test_lead_velocity_setting_scales_the_strike);
    RUN_TEST(test_lead_one_push_is_one_note);
    RUN_TEST(test_lead_rolling_sideways_does_not_touch_the_velocity);
    TEST_SUITE("Drone");
    RUN_TEST(test_drone_rolling_to_a_neighbour_latches_one_chord);
    RUN_TEST(test_drone_leaves_the_held_key_its_chord);
    TEST_SUITE("Bend");
    RUN_TEST(test_bend_does_not_flutter_between_two_chord_tones);
    RUN_TEST(test_bend_returns_to_the_written_pitch);
    RUN_TEST(test_bend_removed_from_its_axis_returns_the_pitch);
    RUN_TEST(test_bend_range_reaches_the_synth);
    TEST_SUITE("Macro");
    RUN_TEST(test_macro_sends_nothing_until_the_stick_moves);
    RUN_TEST(test_macro_puts_controllers_back_when_left);
    RUN_TEST(test_panic_puts_macro_controllers_back);
    RUN_TEST(test_macro_changing_the_controller_puts_the_old_one_back);
    RUN_TEST(test_macro_aftertouch_is_silent_at_rest);
    TEST_SUITE("Keypad as joystick, resets");
    RUN_TEST(test_keypad_rolling_between_keys_keeps_the_second);
    RUN_TEST(test_keypad_switching_over_with_a_key_down_leaves_nothing_on);
    RUN_TEST(test_first_push_after_a_reset_counts);
    test_print_result();
    return (g_fail > 0) ? 1 : 0;
}
