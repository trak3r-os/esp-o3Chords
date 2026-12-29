#include "engine/midi_scheduler.h"

#include <algorithm>

#include "esp_log.h"
#include "esp_timer.h"

static const char* TAG = "MidiSched";

namespace engine {

void MidiScheduler::note_on(uint8_t, uint8_t channel, uint8_t note, uint8_t velocity) {
  if (router_) router_->note_on(channel, note, velocity);
}

void MidiScheduler::note_off(uint8_t, uint8_t channel, uint8_t note) {
  if (router_) router_->note_off(channel, note, 0);
}

bool MidiScheduler::start(midi::Router* router, uint8_t channel) {
  router_ = router;
  channel_ = channel;
  if (ledger_ == &owned_ledger_) owned_ledger_.set_sink(this);

  mutex_ = xSemaphoreCreateMutex();
  if (!mutex_) {
    ESP_LOGE(TAG, "Failed to create mutex");
    return false;
  }

  esp_timer_create_args_t args{};
  args.callback = timer_callback;
  args.arg = this;
  args.name = "midi_sched";
  args.dispatch_method = ESP_TIMER_TASK;  // Run in esp_timer task (priority 22)

  esp_err_t err = esp_timer_create(&args, &timer_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to create timer: %s", esp_err_to_name(err));
    return false;
  }

  ESP_LOGI(TAG, "Started (esp_timer, microsecond precision)");
  return true;
}

void MidiScheduler::stop() {
  if (timer_) {
    esp_timer_stop(timer_);
    esp_timer_delete(timer_);
    timer_ = nullptr;
  }
  if (mutex_) {
    vSemaphoreDelete(mutex_);
    mutex_ = nullptr;
  }
}

void MidiScheduler::set_channel(uint8_t ch) {
  xSemaphoreTake(mutex_, portMAX_DELAY);
  if (ch != channel_) {
    silence_locked();  // Cancel this scheduler's source, preserving other owners.
  }
  channel_ = ch;
  xSemaphoreGive(mutex_);
}

bool MidiScheduler::schedule(const ScheduledEvent& event) {
  return schedule_batch(&event, 1);
}

bool MidiScheduler::insert(ScheduledEvent event) {
  if (queue_.full()) return false;
  const bool source_default = event.source == 0;
  if (source_default) event.source = source_id_;
  if (event.channel == 0 && source_default) event.channel = channel_;
  if (event.generation == 0) event.generation = ledger_->generation_for(event.source);
  event.route_mask = route_mask_;
  event.sequence = next_sequence_++;
  if (next_sequence_ == 0) next_sequence_ = 1;
  const auto pos = std::upper_bound(queue_.begin(), queue_.end(), event,
      [](const ScheduledEvent& a, const ScheduledEvent& b) {
        return a.due_ms < b.due_ms ||
               (a.due_ms == b.due_ms && a.sequence < b.sequence);
      });
  queue_.insert(pos, event);
  return true;
}

bool MidiScheduler::schedule_batch(const ScheduledEvent* events, size_t count) {
  if (count == 0) return true;
  if (!events || !mutex_) return false;
  xSemaphoreTake(mutex_, portMAX_DELAY);
  if (count > kMaxQueue - queue_.size()) {
    // A rejected off may belong to an already sounding note. Fail closed instead
    // of partially accepting a phrase or silently losing its release.
    for (size_t i = 0; i < count; ++i)
      if (events[i].strike == 0) drop_source(events[i].source ? events[i].source : source_id_);
    arm_next();
    ESP_LOGW(TAG, "Event queue overflow: batch rejected");
    xSemaphoreGive(mutex_);
    return false;
  }
  for (size_t i = 0; i < count; ++i) insert(events[i]);
  arm_next();
  xSemaphoreGive(mutex_);
  return true;
}

uint64_t MidiScheduler::cancel_unstarted(app::contract::SourceId source) {
  xSemaphoreTake(mutex_, portMAX_DELAY);
  const uint64_t now_ms = dispatch_due();
  // Each strike by its own head, not everything after the first one waiting: a
  // jump in tempo can leave an earlier strike due after a later one, which then
  // sounds already and needs its note-off.
  for (size_t i = 0; i < queue_.size();) {
    if (queue_[i].source != source || !queue_[i].head) { ++i; continue; }
    const uint32_t strike = queue_[i].strike;  // its other events all come later
    for (auto it = queue_.begin() + i; it != queue_.end();) {
      if (it->source == source && it->strike == strike) it = queue_.erase(it);
      else ++it;
    }
  }
  arm_next();
  xSemaphoreGive(mutex_);
  return now_ms;
}

void MidiScheduler::cut(app::contract::SourceId source, uint32_t strike) {
  xSemaphoreTake(mutex_, portMAX_DELAY);
  cut_locked(source, strike);
  arm_next();
  xSemaphoreGive(mutex_);
}

void MidiScheduler::cut_locked(app::contract::SourceId source, uint32_t strike) {
  for (auto it = queue_.begin(); it != queue_.end();) {
    if (it->source == source && it->strike < strike && it->type != EventType::kPitchBend) it = queue_.erase(it);
    else ++it;
  }
  for (size_t i = 0; i < tokens_.size();) {
    if (tokens_[i].source == source && tokens_[i].strike < strike) end_token(i);
    else ++i;
  }
}

bool MidiScheduler::sustain(app::contract::SourceId source, uint8_t channel, const uint8_t* notes,
                            size_t count, uint8_t velocity) {
  xSemaphoreTake(mutex_, portMAX_DELAY);
  const uint64_t now_ms = dispatch_due();
  const auto wanted = [&](uint8_t note, uint8_t on_channel) {
    return on_channel == channel && std::find(notes, notes + count, note) != notes + count;
  };
  // Of what is waiting, only the chord notes still to come of a strum stay.
  for (auto it = queue_.begin(); it != queue_.end();) {
    if (it->source != source || it->type == EventType::kPitchBend) { ++it; continue; }
    if (it->type == EventType::kNoteOn && it->velocity > 0 && wanted(it->note, it->channel)) {
      it->strike = 0;
      it->head = false;
      ++it;
    } else {
      it = queue_.erase(it);
    }
  }
  for (size_t i = 0; i < tokens_.size();) {
    if (tokens_[i].source == source && !wanted(tokens_[i].note, tokens_[i].channel)) { end_token(i); continue; }
    if (tokens_[i].source == source) tokens_[i].strike = 0;
    ++i;
  }
  bool complete = true;
  for (size_t n = 0; n < count && complete; ++n) {
    const uint8_t note = notes[n];
    const bool ringing = std::any_of(tokens_.begin(), tokens_.end(), [&](const ActiveToken& t) {
      return t.source == source && t.note == note;
    });
    const bool coming = std::any_of(queue_.begin(), queue_.end(), [&](const ScheduledEvent& e) {
      return e.source == source && e.type == EventType::kNoteOn && e.note == note;
    });
    if (ringing || coming) continue;
    complete = insert(ScheduledEvent{now_ms, 0, EventType::kNoteOn, note, velocity, 0, source, channel});
  }
  if (!complete) drop_source(source);
  arm_next();
  xSemaphoreGive(mutex_);
  return complete;
}

size_t MidiScheduler::queued(app::contract::SourceId source) {
  xSemaphoreTake(mutex_, portMAX_DELAY);
  size_t count = 0;
  for (const auto& ev : queue_) if (ev.source == source) ++count;
  xSemaphoreGive(mutex_);
  return count;
}

void MidiScheduler::clear() {
  xSemaphoreTake(mutex_, portMAX_DELAY);

  // Do not discard events admitted by another producer sharing this
  // scheduler.  Their source and captured channel remain valid.
  for (auto it = queue_.begin(); it != queue_.end();) {
    if (it->source == source_id_) it = queue_.erase(it);
    else ++it;
  }
  arm_next();

  xSemaphoreGive(mutex_);
}

void MidiScheduler::all_notes_off() {
  xSemaphoreTake(mutex_, portMAX_DELAY);

  silence_locked();
  xSemaphoreGive(mutex_);
}

void MidiScheduler::all_notes_off(app::contract::SourceId source) {
  xSemaphoreTake(mutex_, portMAX_DELAY);
  silence_source_locked(source);
  xSemaphoreGive(mutex_);
}

void MidiScheduler::invalidate_source(app::contract::SourceId source) {
  xSemaphoreTake(mutex_, portMAX_DELAY);
  silence_source_locked(source);
  ledger_->invalidate_source(source);
  xSemaphoreGive(mutex_);
}

void MidiScheduler::silence_locked() {
  silence_source_locked(source_id_);
}

void MidiScheduler::silence_source_locked(app::contract::SourceId source) {
  drop_source(source);
  arm_next();
}

void MidiScheduler::drop_source(app::contract::SourceId source) {
  // Remove only this source's queued work.
  for (auto it = queue_.begin(); it != queue_.end();) {
    if (it->source == source) it = queue_.erase(it);
    else ++it;
  }

  // Release only this scheduler's owner.  A ledger release emits a physical
  // Note Off only when no other source still owns the same voice.
  ledger_->release_source(source);
  for (auto it = tokens_.begin(); it != tokens_.end();) {
    if (it->source == source) it = tokens_.erase(it);
    else ++it;
  }
}

void MidiScheduler::end_token(size_t index) {
  const ActiveToken ended = tokens_[index];
  for (auto it = queue_.begin(); it != queue_.end(); ++it) {
    if (it->type == EventType::kNoteOff && it->source == ended.source && it->note == ended.note &&
        it->strike == ended.strike) {
      queue_.erase(it);
      break;
    }
  }
  ledger_->release(ended.token);
  tokens_.erase(tokens_.begin() + index);
}

util::FixedVec<uint8_t, 32> MidiScheduler::active_notes() {
  xSemaphoreTake(mutex_, portMAX_DELAY);
  util::FixedVec<uint8_t, 32> copy;
  for (uint8_t note : ledger_->active_notes()) copy.push_back(note);
  xSemaphoreGive(mutex_);
  return copy;
}

// --- Private ---

void MidiScheduler::timer_callback(void* arg) {
  auto* self = static_cast<MidiScheduler*>(arg);
  xSemaphoreTake(self->mutex_, portMAX_DELAY);

  self->arm_next();

  xSemaphoreGive(self->mutex_);
}

uint64_t MidiScheduler::dispatch_due() {
  const uint64_t now_ms = esp_timer_get_time() / 1000;
  if (!router_) return now_ms;

  // Dispatch all events whose time has come (queue is sorted ascending).
  while (!queue_.empty() && queue_.front().due_ms <= now_ms) {
    const ScheduledEvent ev = queue_.front();
    const bool stale = ev.generation != ledger_->generation_for(ev.source);

    // Queue admission is not enough: reserve the complete due phrase in the
    // shared ledger before any note-on is published.
    if (!stale && ev.type == EventType::kNoteOn && ev.velocity > 0) {
      start_phrase(now_ms);
      continue;
    }
    queue_.erase(queue_.begin());

    switch (ev.type) {
      case EventType::kNoteOn:
      case EventType::kNoteOff:
        // Generation is captured at admission. A Panic or other barrier may
        // advance the ledger before this deadline; a stale attack is discarded,
        // never reinterpreted using the current generation. A stale release
        // still has to forget the note, which the barrier itself silenced.
        if (stale && ev.type == EventType::kNoteOn && ev.velocity > 0) break;
        for (size_t i = 0; i < tokens_.size(); ++i) {
          if (tokens_[i].note == ev.note && tokens_[i].source == ev.source && tokens_[i].strike == ev.strike) {
            ledger_->release(tokens_[i].token);
            tokens_.erase(tokens_.begin() + i);
            break;
          }
        }
        break;

      case EventType::kCut:
        cut_locked(ev.source, ev.strike);
        break;

      case EventType::kPitchBend:
        if (!stale) router_->pitch_bend(channel_, ev.bend);
        break;
    }
  }
  return now_ms;
}

// Starts the due note-ons at the front of the queue that belong together, as
// one chord: all of them sound or none does.
void MidiScheduler::start_phrase(uint64_t now_ms) {
  const ScheduledEvent first = queue_.front();
  const bool strike = first.strike != 0;
  struct { uint8_t note; uint8_t channel; uint32_t strike; } phrase[kMaxPhrase];
  app::contract::NoteIntent intents[kMaxPhrase]{};
  app::contract::VoiceToken admitted[kMaxPhrase]{};
  size_t count = 0;
  while (count < kMaxPhrase && !queue_.empty()) {
    const auto& ev = queue_.front();
    if (ev.due_ms > now_ms || ev.type != EventType::kNoteOn || ev.velocity == 0 ||
        ev.source != first.source || ev.generation != first.generation || (ev.strike != 0) != strike) break;
    phrase[count] = {ev.note, ev.channel, ev.strike};
    intents[count] = {ev.source, ev.generation, ev.channel, ev.note, ev.velocity, ev.route_mask};
    ++count;
    queue_.erase(queue_.begin());
  }

  if (strike) {
    // A note of this source that still rings is released first, or its owner
    // count would hide the new attack; so are the oldest when too many ring.
    size_t ringing = 0;
    for (size_t i = 0; i < tokens_.size();) {
      const bool again = tokens_[i].source == first.source &&
          std::any_of(phrase, phrase + count, [&](const auto& p) {
            return p.note == tokens_[i].note && p.channel == tokens_[i].channel;
          });
      if (again) { end_token(i); continue; }
      if (tokens_[i].source == first.source) ++ringing;
      ++i;
    }
    for (size_t i = 0; i < tokens_.size() && ringing + count > kMaxStrikeNotes;) {
      if (tokens_[i].source == first.source) { end_token(i); --ringing; }
      else ++i;
    }
  }

  if (tokens_.size() + count > kMaxActive || !ledger_->acquire_batch(intents, count, admitted, strike)) {
    drop_source(first.source);
    if (admission_failure_callback_) admission_failure_callback_(admission_failure_arg_, first.source);
    return;
  }
  for (size_t i = 0; i < count; ++i)
    tokens_.push_back({phrase[i].note, first.source, admitted[i], phrase[i].channel, phrase[i].strike});
}

void MidiScheduler::arm_next() {
  // Always stop before re-arming: the timer may have fired and its callback
  // still be waiting for the mutex, so nothing here knows whether it is armed.
  // Stopping a timer that is not armed is harmless.
  esp_timer_stop(timer_);

  dispatch_due();
  if (queue_.empty()) return;

  // Aim at the start of the due millisecond, not a whole number of
  // milliseconds from now: that would fire up to one late.
  const uint64_t due_us = queue_.front().due_ms * 1000;
  const uint64_t now_us = esp_timer_get_time();
  const uint64_t delta_us = due_us > now_us ? due_us - now_us : 1;

  const esp_err_t err = esp_timer_start_once(timer_, delta_us);
  if (err != ESP_OK) ESP_LOGE(TAG, "arm_next failed: %s", esp_err_to_name(err));
}

}  // namespace engine
