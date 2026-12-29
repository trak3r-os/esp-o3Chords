// Tests: what Morph's eight directions make of each chord of the scale
// (app/morph.cpp). A push has to sound right on every degree without the
// player thinking about which degree it is.

#include "../framework.h"

#include "app/morph.h"
#include "app/progression_modes.h"
#include "engine/music_theory.h"

#include <set>
#include <string>
#include <vector>

using namespace app;

static constexpr int kE = 0, kNE = 1, kN = 2, kNW = 3, kW = 4, kSW = 5, kS = 6, kSE = 7;

struct Scale {
    AppState state;
    engine::Engine engine;
    explicit Scale(ProgressionMode mode) {
        state.sanitize();
        engine.begin();
        apply_progression_mode(engine, mode, state.settings());
    }
    const engine::ProgressionStep& step(int degree) {
        return engine.progression().steps()[static_cast<size_t>(degree - 1)];
    }
    std::string morph(int degree, int dir) {
        return harmony::morph_quality(state.settings(), engine, step(degree), static_cast<uint8_t>(dir));
    }
    std::string label(int degree, int dir) {
        char out[12];
        harmony::chord_label(state.settings(), step(degree), morph(degree, dir).c_str(), out, sizeof(out));
        return out;
    }
    // Pitch classes of `quality` on that degree that are neither in the scale
    // nor in the written chord.
    int foreign(int degree, const std::string& quality) {
        const int8_t* scale = nullptr;
        size_t count = 0;
        engine::scale_steps_for_name(state.settings().scale, &scale, &count);
        std::set<int> known;
        const int key = engine::key_offset_from_str(state.settings().key);
        for (size_t i = 0; i < count; ++i) known.insert((key + scale[i]) % 12);
        const int root = engine::progression_step_root_offset(state.settings(), step(degree));
        const auto pcs = [&](const std::string& q) {
            std::vector<int> v;
            if (const auto* c = engine::chord_for_quality(engine, q)) for (int8_t i : c->intervals) v.push_back((root + i) % 12);
            return v;
        };
        for (int pc : pcs(step(degree).chord_quality)) known.insert(pc);
        int n = 0;
        for (int pc : pcs(quality)) n += known.count(pc) ? 0 : 1;
        return n;
    }
};

static const ProgressionMode kDiatonic[] = {ProgressionMode::kMajor, ProgressionMode::kNaturalMinor,
    ProgressionMode::kHarmonicMinor, ProgressionMode::kDorian, ProgressionMode::kMixolydian, ProgressionMode::kSevenths};

static void test_up_adds_the_seventh_the_scale_has_there() {
    Scale major(ProgressionMode::kMajor);
    const char* expected[] = {"Cmaj7", "Dm7", "Em7", "Fmaj7", "G7", "Am7", "Bm7b5"};
    for (int d = 1; d <= 7; ++d) ASSERT_STREQ(major.label(d, kN).c_str(), expected[d - 1]);
    Scale minor(ProgressionMode::kNaturalMinor);
    const char* minor_expected[] = {"Cm7", "Dm7b5", "D#maj7", "Fm7", "Gm7", "G#maj7", "A#7"};
    for (int d = 1; d <= 7; ++d) ASSERT_STREQ(minor.label(d, kN).c_str(), minor_expected[d - 1]);
    Scale harmonic(ProgressionMode::kHarmonicMinor);
    ASSERT_STREQ(harmonic.label(5, kN).c_str(), "G7");
    ASSERT_STREQ(harmonic.label(7, kN).c_str(), "Bdim7");
    ASSERT_STREQ(harmonic.label(1, kN).c_str(), "CmMaj7");  // the leading note, not B flat
    ASSERT_STREQ(harmonic.label(4, kN).c_str(), "Fm7");
    // Genre progressions run on the major scale: a minor chord there is no
    // harmonic minor tonic.
    for (int m = static_cast<int>(ProgressionMode::kSalsa); m <= static_cast<int>(ProgressionMode::kFlamenco); ++m) {
        Scale genre(static_cast<ProgressionMode>(m));
        for (int d = 1; d <= static_cast<int>(genre.engine.progression().steps().size()); ++d)
            ASSERT_TRUE(genre.morph(d, kN) != "min-maj7");
    }
}

static void test_down_turns_major_into_minor_and_back() {
    Scale major(ProgressionMode::kMajor);
    ASSERT_STREQ(major.label(1, kS).c_str(), "Cm");
    ASSERT_STREQ(major.label(4, kS).c_str(), "Fm");   // the borrowed iv
    ASSERT_STREQ(major.label(2, kS).c_str(), "D");    // the secondary dominant's triad
    Scale sevenths(ProgressionMode::kSevenths);
    ASSERT_STREQ(sevenths.label(1, kS).c_str(), "Cm7");
    ASSERT_STREQ(sevenths.label(2, kS).c_str(), "D7");
}

static void test_the_other_directions_on_the_tonic() {
    Scale major(ProgressionMode::kMajor);
    ASSERT_STREQ(major.label(1, kNE).c_str(), "Cmaj9");
    ASSERT_STREQ(major.label(5, kNE).c_str(), "G9");
    ASSERT_STREQ(major.label(1, kE).c_str(), "Csus4");
    ASSERT_STREQ(major.label(1, kSE).c_str(), "Csus2");
    ASSERT_STREQ(major.label(1, kSW).c_str(), "Cdim");
    ASSERT_STREQ(major.label(1, kW).c_str(), "C6");
    ASSERT_STREQ(major.label(1, kNW).c_str(), "Cadd9");
}

static void test_every_outcome_is_a_known_chord_different_from_the_written_one() {
    for (const auto mode : kDiatonic) {
        Scale s(mode);
        for (int d = 1; d <= 7; ++d) {
            for (int dir = 0; dir < 8; ++dir) {
                const auto q = s.morph(d, dir);
                ASSERT_TRUE(engine::chord_for_quality(s.engine, q) != nullptr);
                ASSERT_TRUE(q != s.step(d).chord_quality);
            }
        }
    }
}

// Seven of the directions stay close to the key; diminished (SW) and the
// major/minor flip (S) are there to leave it, but only by two notes.
static void test_outcomes_stay_close_to_the_scale() {
    for (const auto mode : kDiatonic) {
        Scale s(mode);
        for (int d = 1; d <= 7; ++d)
            for (int dir = 0; dir < 8; ++dir)
                ASSERT_LE(s.foreign(d, s.morph(d, dir)), dir == kS || dir == kSW ? 2 : 1);
    }
}

static void test_eight_directions_give_at_least_six_different_chords() {
    for (const auto mode : {ProgressionMode::kMajor, ProgressionMode::kNaturalMinor}) {
        Scale s(mode);
        for (int d = 1; d <= 7; ++d) {
            std::set<std::string> seen;
            for (int dir = 0; dir < 8; ++dir) seen.insert(s.morph(d, dir));
            // A diminished chord has few relatives in its key.
            ASSERT_GE(static_cast<int>(seen.size()), engine::quality_is_dim(s.step(d).chord_quality) ? 6 : 8);
        }
    }
}

static void test_genre_progressions_morph_too() {
    for (int m = 0; m <= static_cast<int>(ProgressionMode::kFlamenco); ++m) {
        Scale s(static_cast<ProgressionMode>(m));
        for (int d = 1; d <= static_cast<int>(s.engine.progression().steps().size()); ++d)
            for (int dir = 0; dir < 8; ++dir)
                ASSERT_TRUE(engine::chord_for_quality(s.engine, s.morph(d, dir)) != nullptr);
    }
}

// A style whose home chord is minor hands its own scale over: bVII leads home
// there, and is no maj7 of the major scale its degrees are counted in.
static void test_a_given_scale_decides_the_seventh() {
    Scale trap(ProgressionMode::kTrap);
    const auto up = [&](int degree, const char* scale) {
        return std::string(harmony::morph_quality(trap.state.settings(), trap.engine, trap.step(degree), 2, scale));
    };
    ASSERT_STREQ(up(3, nullptr).c_str(), "maj7");
    ASSERT_STREQ(up(3, "Natural Minor").c_str(), "dom7");
    ASSERT_STREQ(up(2, "Natural Minor").c_str(), "maj7");
    ASSERT_STREQ(up(1, "Natural Minor").c_str(), "min7");
    ASSERT_STREQ(up(1, "Harmonic Minor").c_str(), "min-maj7");
}

static void test_labels_fit_a_compass_cell() {
    for (const auto mode : kDiatonic) {
        Scale s(mode);
        for (int d = 1; d <= 7; ++d) for (int dir = 0; dir < 8; ++dir) {
            ASSERT_LE(static_cast<int>(std::string(harmony::quality_label(s.morph(d, dir).c_str())).size()), 5);
            ASSERT_LE(static_cast<int>(s.label(d, dir).size()), 7);
        }
    }
    ASSERT_STREQ(harmony::quality_label("half-dim7"), "m7b5");
    ASSERT_STREQ(harmony::quality_label("min-maj7"), "mMaj7");
    ASSERT_STREQ(harmony::quality_label("dom7"), "7");
    ASSERT_STREQ(harmony::quality_label(""), "--");
}

int main() {
    TEST_SUITE("Morph — outcomes per degree and direction");
    RUN_TEST(test_up_adds_the_seventh_the_scale_has_there);
    RUN_TEST(test_down_turns_major_into_minor_and_back);
    RUN_TEST(test_the_other_directions_on_the_tonic);
    RUN_TEST(test_every_outcome_is_a_known_chord_different_from_the_written_one);
    RUN_TEST(test_outcomes_stay_close_to_the_scale);
    RUN_TEST(test_eight_directions_give_at_least_six_different_chords);
    RUN_TEST(test_genre_progressions_morph_too);
    RUN_TEST(test_a_given_scale_decides_the_seventh);
    RUN_TEST(test_labels_fit_a_compass_cell);
    test_print_result();
    return (g_fail > 0) ? 1 : 0;
}
