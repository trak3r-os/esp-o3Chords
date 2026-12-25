// Tests: what the presets for lines, chord colours and expression do under a
// player's hands — Lead, Drone, Discover, Voicings, Bend and Macro — and the
// scale every line follows. Listens to the MIDI that comes out.

#include "../framework.h"
#include "joy_player.h"

#include "app/modulation_recipe.h"
#include "app/morph.h"
#include "app/parameters.h"

#include <cstdlib>
#include <set>

using namespace joytest;

static constexpr int kE = 0, kNE = 1, kN = 2, kNW = 3, kW = 4, kS = 6;
static constexpr int kChordChannel = 0, kLeadChannel = 3;

using Pcs = std::set<int>;
static Pcs pcs_of(const std::vector<int>& notes) {
    Pcs out;
    for (int n : notes) out.insert(n % 12);
    return out;
}

static std::string note_name(int note) {
    char label[8];
    engine::midi_note_label(note, label, sizeof(label));
    return label;
}

static std::string cell(int dir, Player& p) { return p.screen().compass[dir]; }

// -- Lead: the staircase -------------------------------------------------------

static void test_lead_first_push_plays_the_note_on_the_screen() {
    for (int dir : {kN, kS}) {
        Player p(PresetId::kLead);
        ASSERT_STREQ(p.screen().current, "C5");
        p.push(dir);
        ASSERT_TRUE(p.out.notes(kLeadChannel) == std::vector<int>{72});
        ASSERT_STREQ(p.screen().current, "C5");
    }
}

static void test_lead_steps_after_the_first_push() {
    Player p(PresetId::kLead);
    for (int i = 0; i < 4; ++i) p.flick(kN);
    p.flick(kS);
    ASSERT_TRUE(p.out.notes(kLeadChannel) == (std::vector<int>{72, 74, 76, 77, 76}));
    ASSERT_STREQ(p.screen().current, "E5");
    ASSERT_TRUE(p.ringing(kLeadChannel).empty());
}

// Another key, scale, source or octave puts another note on the screen: that
// one is due before the line goes on.
static void test_lead_plays_the_shown_note_after_the_staircase_changes() {
    using Change = void (*)(contract::Config&);
    for (Change change : {Change([](contract::Config& c) { c.key = 2; }),
                          Change([](contract::Config& c) { c.scale = static_cast<uint8_t>(ProgressionMode::kNaturalMinor); }),
                          Change([](contract::Config& c) { c.joy_families.notes.source = NoteSource::kPentatonic; }),
                          Change([](contract::Config& c) { c.joy_families.notes.octave = 0; })}) {
        Player p(PresetId::kLead);
        p.flick(kN);
        p.flick(kN);
        p.flick(kN);
        p.edit(change);
        const std::string shown = p.screen().current;
        p.out.clear();
        p.flick(kN);
        ASSERT_EQ(p.out.notes(kLeadChannel).size(), 1u);
        ASSERT_STREQ(note_name(p.out.notes(kLeadChannel)[0]).c_str(), shown.c_str());
        ASSERT_STREQ(p.screen().current, shown.c_str());
        p.flick(kN);
        ASSERT_TRUE(p.screen().current != shown);
    }
}

// Velocity is the stick's other axis: setting it is not a step.
static void test_lead_velocity_does_not_use_up_the_first_push() {
    Player p(PresetId::kLead);
    p.flick(kE);
    ASSERT_TRUE(p.out.notes(kLeadChannel).empty());
    p.flick(kN);
    ASSERT_TRUE(p.out.notes(kLeadChannel) == std::vector<int>{72});
}

static void test_lead_starts_over_when_chosen_again() {
    Player p(PresetId::kLead);
    p.flick(kN);
    p.flick(kN);
    p.select(PresetId::kBend);
    p.select(PresetId::kLead);
    ASSERT_STREQ(p.screen().current, "C5");
    p.out.clear();
    p.flick(kN);
    ASSERT_TRUE(p.out.notes(kLeadChannel) == std::vector<int>{72});
}

// -- Drone ---------------------------------------------------------------------

static void test_drone_cells_name_the_lowest_note_that_sounds() {
    for (int octave : {-1, 0, 1}) {
        Player p(PresetId::kDrone);
        p.edit([octave](contract::Config& c) { c.joy_families.notes.octave = static_cast<int8_t>(octave); });
        for (int dir = 0; dir < 8; ++dir) {
            const std::string shown = cell(dir, p);
            p.flick(dir);
            ASSERT_TRUE(p.ringing(kChordChannel).size() >= 3);
            ASSERT_STREQ(note_name(p.ringing(kChordChannel)[0]).c_str(), shown.c_str());
            p.flick(dir);  // the same push again lets it go
            ASSERT_TRUE(p.ringing(kChordChannel).empty());
        }
    }
}

// Before any chord has been played there is nothing but the first degree to
// build on. The direction pushed last must not be taken for one.
static void test_drone_base_stays_put_before_the_first_chord() {
    for (const auto source : {NoteSource::kChordTones, NoteSource::kIntervals}) {
        Player p(PresetId::kDrone);
        p.edit([&](contract::Config& c) { c.joy_families.notes.source = source; });
        const auto before = joystick_preview(p.ctx);
        for (const int d : {2, 0, 6, 4}) {
            p.push(d);
            p.let_go();
            const auto after = joystick_preview(p.ctx);
            for (int i = 0; i < 8; ++i) ASSERT_STREQ(after.compass[i], before.compass[i]);
        }
    }
}

static void test_discover_ranking_stays_put_before_the_first_chord() {
    Player p(PresetId::kDiscover);
    const auto before = joystick_preview(p.ctx);
    p.push(2);
    p.let_go();
    const auto after = joystick_preview(p.ctx);
    for (int i = 0; i < 8; ++i) ASSERT_STREQ(after.compass[i], before.compass[i]);
}

static void test_drone_eighth_place_is_the_first_chord_an_octave_up() {
    Player p(PresetId::kDrone);
    p.flick(kN);
    const auto low = p.ringing(kChordChannel);
    p.flick(kN);
    p.flick(kNW);
    auto high = p.ringing(kChordChannel);
    for (int& n : high) n -= 12;
    ASSERT_TRUE(low == high);
    ASSERT_STREQ(cell(kN, p).c_str(), "C3");
    ASSERT_STREQ(cell(kNW, p).c_str(), "C4");
}

// -- Voicings ------------------------------------------------------------------

static void test_voicings_reshape_a_held_chord_from_every_direction() {
    for (int dir = 0; dir < 8; ++dir) {
        Player p(PresetId::kVoicings, ProgressionMode::kSevenths);
        p.push(dir == kN ? kS : kN);  // start from another shape
        p.let_go();
        p.hold_degree(1);
        const auto before = p.ringing(kChordChannel);
        p.out.clear();
        p.push(dir);
        const auto now = p.ringing(kChordChannel);
        // Close is how these chords are written already.
        ASSERT_TRUE(dir == kNE || now != before);
        ASSERT_TRUE(now == p.held_chord());
        // Only what was not sounding is struck, and nothing on the lead channel.
        for (int n : p.out.notes()) ASSERT_TRUE(std::count(before.begin(), before.end(), n) == 0);
        ASSERT_TRUE(p.out.notes(kLeadChannel).empty());
        p.let_go();
        ASSERT_TRUE(p.ringing(kChordChannel) == now);
        // The shape is what the key plays from now on, and its release ends it.
        p.release_degree(1);
        p.wait(50);
        ASSERT_TRUE(p.ringing(kChordChannel).empty());
        p.hold_degree(1);
        ASSERT_TRUE(p.ringing(kChordChannel) == now);
        p.release_degree(1);
    }
}

static void test_voicings_are_silent_without_a_held_chord() {
    Player p(PresetId::kVoicings);
    for (int dir = 0; dir < 8; ++dir) p.flick(dir);
    ASSERT_EQ(p.out.count('n'), 0);
}

// -- Discover ------------------------------------------------------------------

// The palette from calm to tense for the chord on `degree`, as the screen
// lays it out: up, up-right, up-left, right, left, down-left, down-right, down.
static std::vector<std::string> discover_order(ProgressionMode mode, int degree, int palette) {
    Player p(PresetId::kDiscover, mode);
    p.edit([palette](contract::Config& c) { c.joy_families.chord.palette = static_cast<uint8_t>(palette); });
    p.hold_degree(degree);
    p.release_degree(degree);
    p.wait(20);
    std::vector<std::string> out;
    for (int dir : {kN, kNE, kNW, kE, kW, 5, 7, kS}) out.push_back(cell(dir, p));
    return out;
}
static int place(const std::vector<std::string>& order, const char* quality) {
    return static_cast<int>(std::find(order.begin(), order.end(), quality) - order.begin());
}
enum { kClassic = 0, kSeventhsPalette = 1, kExtended = 2, kSixths = 3 };

static void test_discover_starts_with_what_the_ear_expects() {
    const auto tonic = discover_order(ProgressionMode::kMajor, 1, kSeventhsPalette);
    ASSERT_STREQ(tonic[0].c_str(), "maj7");
    ASSERT_STREQ(tonic[1].c_str(), "add9");
    const auto second = discover_order(ProgressionMode::kMajor, 2, kSeventhsPalette);
    ASSERT_STREQ(second[0].c_str(), "min7");
    const auto fifth = discover_order(ProgressionMode::kMajor, 5, kSeventhsPalette);
    ASSERT_STREQ(fifth[0].c_str(), "dom7");
    const auto leading = discover_order(ProgressionMode::kMajor, 7, kSeventhsPalette);
    ASSERT_STREQ(leading[0].c_str(), "half-dim7");

    ASSERT_STREQ(discover_order(ProgressionMode::kMajor, 1, kSixths)[0].c_str(), "maj6");
    ASSERT_STREQ(discover_order(ProgressionMode::kMajor, 1, kClassic)[0].c_str(), "maj");
    ASSERT_STREQ(discover_order(ProgressionMode::kMajor, 2, kExtended)[0].c_str(), "min9");
    ASSERT_STREQ(discover_order(ProgressionMode::kMajor, 5, kExtended)[0].c_str(), "dom7");
    ASSERT_STREQ(discover_order(ProgressionMode::kNaturalMinor, 1, kSeventhsPalette)[0].c_str(), "min7");
}

// The bottom of the dial is for the chords that pull away.
static void test_discover_ends_with_the_tense_chords() {
    for (int degree : {1, 4}) {
        const auto order = discover_order(ProgressionMode::kMajor, degree, kSeventhsPalette);
        for (const char* tense : {"aug", "dim7", "half-dim7"}) {
            ASSERT_TRUE(place(order, tense) >= 5);
            ASSERT_TRUE(place(order, tense) > place(order, "sus4"));
            ASSERT_TRUE(place(order, "sus4") > place(order, "maj7"));
        }
    }
    const auto fifth = discover_order(ProgressionMode::kMajor, 5, kSeventhsPalette);
    ASSERT_TRUE(place(fifth, "sus4") < place(fifth, "maj7"));  // the leading seventh spoils a dominant
}

static void test_discover_is_a_ranking_of_the_whole_palette_everywhere() {
    for (int mode = 0; mode < static_cast<int>(ProgressionMode::kCOUNT); ++mode)
        for (int palette = 0; palette < kQualityMapCount; ++palette)
            for (int degree : {1, 4, 5}) {
                const auto order = discover_order(static_cast<ProgressionMode>(mode), degree, palette);
                std::multiset<std::string> shown(order.begin(), order.end()), wanted;
                for (const char* q : kQualityMaps[palette].qualities) wanted.insert(q);
                ASSERT_TRUE(shown == wanted);
            }
}

// Every type a palette can hold has a place in the ranking.
static void test_every_palette_type_has_a_tension() {
    Player p(PresetId::kDiscover);
    const auto& steps = p.engine.progression().steps();
    for (const auto& map : kQualityMaps)
        for (const char* quality : map.qualities)
            ASSERT_TRUE(harmony::quality_tension(p.app_state.settings(), p.engine, steps[0], quality) < 200);
}

// -- The scale of a line -------------------------------------------------------

static const Pcs kMajorPcs{0, 2, 4, 5, 7, 9, 11}, kMixolydianPcs{0, 2, 4, 5, 7, 9, 10}, kMinorPcs{0, 2, 3, 5, 7, 8, 10},
    kHarmonicPcs{0, 2, 3, 5, 7, 8, 11}, kBluesPcs{0, 3, 5, 6, 7, 10};

struct Line { ProgressionMode mode; Pcs scale; };
static const std::vector<Line>& lines() {
    static const std::vector<Line> all = {
        {ProgressionMode::kMajor, kMajorPcs},   {ProgressionMode::kPop, kMajorPcs},
        {ProgressionMode::kBlues, kBluesPcs},   {ProgressionMode::kFunk, kMixolydianPcs},
        {ProgressionMode::kTrap, kMinorPcs},    {ProgressionMode::kFlamenco, kHarmonicPcs},
        {ProgressionMode::kNaturalMinor, kMinorPcs}};
    return all;
}

static void test_lead_walks_the_scale_of_the_style() {
    for (const auto& line : lines()) {
        Player p(PresetId::kLead, line.mode);
        for (int i = 0; i < 8; ++i) p.flick(kN);
        const auto notes = p.out.notes(kLeadChannel);
        ASSERT_EQ(notes.size(), 8u);
        ASSERT_TRUE(std::is_sorted(notes.begin(), notes.end()));
        ASSERT_TRUE(pcs_of(notes) == line.scale);
    }
}

static void test_harp_strings_and_solo_follow_the_scale_of_the_style() {
    for (const auto& line : lines()) {
        Player harp(PresetId::kHarp, line.mode);
        harp.edit([](contract::Config& c) { c.joy_families.notes.source = NoteSource::kScale; });
        harp.wait(20);
        const auto s = harp.screen();
        ASSERT_TRUE(pcs_of(std::vector<int>(s.harp_notes, s.harp_notes + s.harp_count)) == line.scale);
    }
    // Over the home chord an improvised line stays in the style's scale and
    // the chord itself, but for passing notes.
    for (const auto& line : lines()) {
        Player p(PresetId::kSolo, line.mode);
        p.hold_degree(1);
        Pcs home = line.scale;
        for (int n : p.held_chord()) home.insert(n % 12);
        p.out.clear();
        p.push(kE);
        p.wait(12000);
        const auto notes = p.out.notes(kLeadChannel);
        ASSERT_TRUE(notes.size() > 10);
        const int outside = static_cast<int>(std::count_if(notes.begin(), notes.end(), [&](int n) { return !home.count(n % 12); }));
        ASSERT_TRUE(outside * 5 <= static_cast<int>(notes.size()));
    }
}

static void test_pentatonic_is_minor_where_the_scale_is() {
    const auto source = [](ProgressionMode mode) {
        Player p(PresetId::kLead, mode);
        p.edit([](contract::Config& c) { c.joy_families.notes.source = NoteSource::kPentatonic; });
        for (int i = 0; i < 6; ++i) p.flick(kN);
        return pcs_of(p.out.notes(kLeadChannel));
    };
    const Pcs major{0, 2, 4, 7, 9}, minor{0, 3, 5, 7, 10};
    for (auto mode : {ProgressionMode::kMajor, ProgressionMode::kMixolydian, ProgressionMode::kFunk}) ASSERT_TRUE(source(mode) == major);
    for (auto mode : {ProgressionMode::kNaturalMinor, ProgressionMode::kDorian, ProgressionMode::kHarmonicMinor,
                      ProgressionMode::kBlues, ProgressionMode::kTrap, ProgressionMode::kFlamenco})
        ASSERT_TRUE(source(mode) == minor);
}

// Bass lays the same scale round the dial, from the tonic at the top.
static void test_bass_has_the_scale_of_the_style_round_the_dial() {
    for (const auto& line : lines()) {
        Player p(PresetId::kBass, line.mode);
        p.flick(kN);
        ASSERT_TRUE(p.out.notes(kChordChannel) == std::vector<int>{36});
        for (int dir = 0; dir < 8; ++dir) {
            const std::string shown = cell(dir, p);
            p.flick(dir);
            ASSERT_STREQ(note_name(p.out.notes(kChordChannel).back()).c_str(), shown.c_str());
        }
        ASSERT_TRUE(pcs_of(p.out.notes(kChordChannel)) == line.scale);
    }
}

static void test_morph_follows_the_scale_of_the_style() {
    Player trap(PresetId::kMorph, ProgressionMode::kTrap);
    trap.hold_degree(3);  // Bb in C
    ASSERT_STREQ(cell(kN, trap).c_str(), "7");
    trap.push(kN);
    ASSERT_TRUE(pcs_of(trap.held_chord()) == (Pcs{10, 2, 5, 8}));
    Player flamenco(PresetId::kMorph, ProgressionMode::kFlamenco);
    flamenco.hold_degree(1);
    ASSERT_STREQ(cell(kN, flamenco).c_str(), "mMaj7");
}

// Chords go on being built from the engine's scale.
static void test_the_chords_keep_the_engine_scale() {
    for (auto mode : {ProgressionMode::kBlues, ProgressionMode::kFunk, ProgressionMode::kTrap, ProgressionMode::kFlamenco}) {
        Player p(PresetId::kLead, mode);
        ASSERT_STREQ(p.app_state.settings().scale, "Major");
    }
}

// -- Bend and Macro: Curve and Deadzone ----------------------------------------

static int bend_at(uint8_t curve, float x) {
    Player p(PresetId::kBend);
    p.edit([curve](contract::Config& c) {
        c.joy_families.cont.curve = curve;
        c.joy_families.cont.bend_snap = ContBendSnap::kOff;
        c.joy_families.cont.y_target = ContTarget::kAftertouch;
    });
    p.out.clear();
    p.to(x, 0, 50);
    p.wait(50);
    return p.out.bends.empty() ? 0 : p.out.bends.back();
}

static void test_curve_shapes_the_bend() {
    const int linear = bend_at(0, 0.5f), exponential = bend_at(1, 0.5f), logarithmic = bend_at(2, 0.5f);
    ASSERT_TRUE(linear > 0);
    ASSERT_TRUE(exponential > 0 && exponential < linear * 3 / 4);
    ASSERT_TRUE(logarithmic > linear * 5 / 4);
    for (uint8_t curve : {0, 1, 2}) {
        ASSERT_EQ(bend_at(curve, 1.0f), 8191);  // the whole range stays within reach
        ASSERT_EQ(bend_at(curve, -1.0f), -8192);
        ASSERT_TRUE(std::abs(bend_at(curve, 0.5f) + bend_at(curve, -0.5f)) <= 40);  // the same both ways
    }
}

static int widest_vibrato(uint8_t curve) {
    Player p(PresetId::kBend);
    p.edit([curve](contract::Config& c) { c.joy_families.cont.curve = curve; });
    p.to(0, 0.5f, 50);
    p.out.clear();
    p.wait(1500);
    int widest = 0;
    for (int b : p.out.bends) widest = std::max(widest, std::abs(b));
    return widest;
}

static void test_curve_shapes_the_vibrato() {
    const int linear = widest_vibrato(0);
    ASSERT_TRUE(linear > 0);
    ASSERT_TRUE(widest_vibrato(1) < linear * 3 / 4);
    ASSERT_TRUE(widest_vibrato(2) > linear * 5 / 4);
}

// A curve bends the way out from the centre; the centre itself is 63.
static void test_curve_leaves_the_centre_where_it_is() {
    for (uint8_t curve : {0, 1, 2}) {
        Player p(PresetId::kMacro);
        p.edit([curve](contract::Config& c) { c.joy_families.cont.curve = curve; });
        const uint8_t cc = p.cfg().joy_families.cont.x_cc;
        p.to(1, 0, 50);
        ASSERT_EQ(p.out.last_cc(cc), 127);
        p.let_go();
        p.wait(100);
        ASSERT_EQ(p.out.last_cc(cc), 63);
        ASSERT_EQ(modulation::axis_to_cc(0, 0, static_cast<modulation::Curve>(curve)), 63);
    }
}

static void test_deadzone_row_goes_as_far_as_it_works() {
    using contract::ParamId;
    contract::Config c;
    c.joy_families.cont.deadzone = 0;
    for (int i = 0; i < 120; ++i) parameters::mutate(c, ParamId::ContDeadzone, 1);
    ASSERT_EQ(c.joy_families.cont.deadzone, modulation::kMaxDeadzonePercent);
    ASSERT_EQ(modulation::deadzone_units(90), 512 * 90 / 100);
    char label[24], value[24];
    // A value stored by an older version shows what it did all along.
    c.joy_families.cont.deadzone = 100;
    parameters::format(c, ParamId::ContDeadzone, label, sizeof(label), value, sizeof(value));
    ASSERT_TRUE(std::string(value).find("90") != std::string::npos);
    parameters::mutate(c, ParamId::ContDeadzone, -1);
    ASSERT_EQ(c.joy_families.cont.deadzone, 89);
}

int main() {
    TEST_SUITE("Lead — the staircase");
    RUN_TEST(test_lead_first_push_plays_the_note_on_the_screen);
    RUN_TEST(test_lead_steps_after_the_first_push);
    RUN_TEST(test_lead_plays_the_shown_note_after_the_staircase_changes);
    RUN_TEST(test_lead_velocity_does_not_use_up_the_first_push);
    RUN_TEST(test_lead_starts_over_when_chosen_again);

    TEST_SUITE("Drone — chords that stay");
    RUN_TEST(test_drone_cells_name_the_lowest_note_that_sounds);
    RUN_TEST(test_drone_eighth_place_is_the_first_chord_an_octave_up);
    RUN_TEST(test_drone_base_stays_put_before_the_first_chord);
    RUN_TEST(test_discover_ranking_stays_put_before_the_first_chord);

    TEST_SUITE("Voicings — the shape of the chord");
    RUN_TEST(test_voicings_reshape_a_held_chord_from_every_direction);
    RUN_TEST(test_voicings_are_silent_without_a_held_chord);

    TEST_SUITE("Discover — from calm to tense");
    RUN_TEST(test_discover_starts_with_what_the_ear_expects);
    RUN_TEST(test_discover_ends_with_the_tense_chords);
    RUN_TEST(test_discover_is_a_ranking_of_the_whole_palette_everywhere);
    RUN_TEST(test_every_palette_type_has_a_tension);

    TEST_SUITE("The scale of a line");
    RUN_TEST(test_lead_walks_the_scale_of_the_style);
    RUN_TEST(test_harp_strings_and_solo_follow_the_scale_of_the_style);
    RUN_TEST(test_pentatonic_is_minor_where_the_scale_is);
    RUN_TEST(test_bass_has_the_scale_of_the_style_round_the_dial);
    RUN_TEST(test_morph_follows_the_scale_of_the_style);
    RUN_TEST(test_the_chords_keep_the_engine_scale);

    TEST_SUITE("Bend and Macro — Curve and Deadzone");
    RUN_TEST(test_curve_shapes_the_bend);
    RUN_TEST(test_curve_shapes_the_vibrato);
    RUN_TEST(test_curve_leaves_the_centre_where_it_is);
    RUN_TEST(test_deadzone_row_goes_as_far_as_it_works);

    test_print_result();
    return (g_fail > 0) ? 1 : 0;
}
