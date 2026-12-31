#include "event_log.h"

#include <stdio.h>
#include <string.h>

static bool text_has_non_ascii(const char *text) {
  if (text == NULL) {
    return false;
  }
  for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; p++) {
    if (*p >= 0x80u) {
      return true;
    }
  }
  return false;
}

static void copy_entry(EventEntry *dst, EventSource source, EventColor color, const char *text) {
  dst->source = (uint8_t)source;
  dst->color = (uint8_t)color;
  if (text == NULL) {
    dst->text[0] = '\0';
    dst->flags = 0;
    return;
  }
  snprintf(dst->text, EVENT_MAX_LEN, "%s", text);
  dst->flags = text_has_non_ascii(dst->text) ? EVENT_FLAG_NON_ASCII : 0;
}

void event_log_init(EventLog *log) {
  memset(log, 0, sizeof(*log));
}

void event_log_push_history(EventLog *log, EventSource source, EventColor color, const char *text) {
  copy_entry(&log->history[log->history_head], source, color, text);
  log->history_head = (log->history_head + 1) % EVENT_HISTORY_CAPACITY;
  if (log->history_count < EVENT_HISTORY_CAPACITY) {
    log->history_count++;
  }
}

void event_log_enqueue(EventLog *log, EventSource source, EventColor color, const char *text) {
  size_t write_idx;
  if (log->queue_count == EVENT_QUEUE_CAPACITY) {
    // Drop the oldest queued event so newer events always get through.
    write_idx = log->queue_head;
    log->queue_head = (log->queue_head + 1) % EVENT_QUEUE_CAPACITY;
  } else {
    write_idx = (log->queue_head + log->queue_count) % EVENT_QUEUE_CAPACITY;
    log->queue_count++;
  }
  copy_entry(&log->queue[write_idx], source, color, text);
}

bool event_log_pop_to_history(EventLog *log, EventEntry *out) {
  if (log->queue_count == 0) {
    return false;
  }

  const EventEntry *next = &log->queue[log->queue_head];
  log->queue_head = (log->queue_head + 1) % EVENT_QUEUE_CAPACITY;
  log->queue_count--;

  event_log_push_history(log, (EventSource)next->source, (EventColor)next->color, next->text);

  if (out != NULL) {
    *out = *next;
  }
  return true;
}

size_t event_log_history_count(const EventLog *log) {
  return log->history_count;
}

const EventEntry *event_log_get_history(const EventLog *log, size_t age_index) {
  if (age_index >= log->history_count) {
    return NULL;
  }
  size_t idx = (log->history_head + EVENT_HISTORY_CAPACITY - 1 - age_index) % EVENT_HISTORY_CAPACITY;
  return &log->history[idx];
}

bool event_log_has_pending(const EventLog *log) {
  return log->queue_count > 0;
}

const EventEntry *event_log_last_from_source(const EventLog *log, EventSource source,
                                             EventColor color, bool match_color) {
  // Check queued entries newest-to-oldest first.
  for (size_t i = 0; i < log->queue_count; i++) {
    size_t idx = (log->queue_head + log->queue_count - 1 - i) % EVENT_QUEUE_CAPACITY;
    if ((EventSource)log->queue[idx].source == source &&
        (!match_color || (EventColor)log->queue[idx].color == color)) {
      return &log->queue[idx];
    }
  }
  // Then check history newest-to-oldest.
  for (size_t age = 0; age < log->history_count; age++) {
    const EventEntry *entry = event_log_get_history(log, age);
    if (entry != NULL && (EventSource)entry->source == source &&
        (!match_color || (EventColor)entry->color == color)) {
      return entry;
    }
  }
  return NULL;
}
