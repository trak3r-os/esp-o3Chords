// Tests: when edited settings are written to flash.
#include "../framework.h"
#include "app/autosave.h"

using app::Autosave;

// Runs passes 2 ms apart; returns when the save came, or 0.
template <typename Sounding>
static uint32_t first_save(Autosave& autosave, uint32_t from, uint32_t to, uint32_t last_edit, Sounding sounding) {
  for (uint32_t t = from; t < to; t += 2)
    if (autosave.due(t, true, last_edit, sounding(t))) return t;
  return 0;
}

static void test_a_silent_player_saves_a_second_after_the_last_edit() {
  Autosave autosave;
  const uint32_t at = first_save(autosave, 5000, 20000, 5000, [](uint32_t) { return false; });
  ASSERT_TRUE(at >= 6000 && at <= 6010);
}

static void test_nothing_is_written_while_notes_sound() {
  Autosave autosave;
  const uint32_t at = first_save(autosave, 5000, 30000, 5000, [](uint32_t t) { return t <= 12000; });
  ASSERT_TRUE(at >= 12000 + Autosave::kQuietMs && at < 12000 + Autosave::kQuietMs + 20);
}

static void test_the_gaps_of_an_arpeggio_are_not_silence() {
  Autosave autosave;
  // 60 BPM quarter notes with a short gate: 300 ms sounding, 200 ms not.
  const uint32_t at = first_save(autosave, 5000, 30000, 5000, [](uint32_t t) { return t % 500 < 300; });
  ASSERT_EQ(at, 0u);
}

static void test_an_endless_drone_does_not_lose_the_edits() {
  Autosave autosave;
  const uint32_t at = first_save(autosave, 5000, 60000, 5000, [](uint32_t) { return true; });
  ASSERT_TRUE(at >= 6000 + Autosave::kMaxWaitMs && at < 6000 + Autosave::kMaxWaitMs + 20);
}

static void test_failures_are_retried_ever_more_slowly_and_reported() {
  Autosave autosave;
  uint32_t attempts = 0;
  for (uint32_t t = 0; t < 10 * 60000; t += 2) {
    if (!autosave.due(t, true, 0, false)) continue;
    ++attempts;
    autosave.failed(t);
  }
  // Once a second would be 600 writes and as many stalls.
  ASSERT_TRUE(attempts >= 5 && attempts <= 20);
  ASSERT_TRUE(autosave.failing());
  autosave.saved();
  ASSERT_FALSE(autosave.failing());
}

static void test_the_millisecond_counter_may_wrap() {
  Autosave autosave;
  const uint32_t edit = 0xFFFFFF00u;
  bool early = false, saved = false;
  for (uint32_t i = 0; i < 3000; i += 2) {
    if (!autosave.due(edit + i, true, edit, false)) continue;
    early |= i < Autosave::kIdleMs;
    saved = true;
    break;
  }
  ASSERT_TRUE(saved);
  ASSERT_FALSE(early);
}

int main() {
  TEST_SUITE("Autosave");
  RUN_TEST(test_a_silent_player_saves_a_second_after_the_last_edit);
  RUN_TEST(test_nothing_is_written_while_notes_sound);
  RUN_TEST(test_the_gaps_of_an_arpeggio_are_not_silence);
  RUN_TEST(test_an_endless_drone_does_not_lose_the_edits);
  RUN_TEST(test_failures_are_retried_ever_more_slowly_and_reported);
  RUN_TEST(test_the_millisecond_counter_may_wrap);
  test_print_result();
  return g_fail ? 1 : 0;
}
