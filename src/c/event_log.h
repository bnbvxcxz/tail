#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EVENT_MAX_LEN 96
#define EVENT_HISTORY_CAPACITY 20
#if defined(PBL_PLATFORM_APLITE)
  #define EVENT_QUEUE_CAPACITY 8
#else
  #define EVENT_QUEUE_CAPACITY 16
#endif

#define EVENT_FLAG_NON_ASCII (1u << 0)

typedef enum {
  EVENT_SOURCE_SYSTEM = 0,
  EVENT_SOURCE_TIME,
  EVENT_SOURCE_BLUETOOTH,
  EVENT_SOURCE_BATTERY,
  EVENT_SOURCE_FOCUS,
  EVENT_SOURCE_QUIET_TIME,
  EVENT_SOURCE_HEALTH,
  EVENT_SOURCE_EXTERNAL,
} EventSource;

typedef enum {
  EVENT_COLOR_DEFAULT = 0,
  EVENT_COLOR_TIME,
  EVENT_COLOR_GOOD,
  EVENT_COLOR_WARN,
  EVENT_COLOR_ALERT,
  EVENT_COLOR_INFO,
  EVENT_COLOR_MUTED,
  EVENT_COLOR_ACCENT,
} EventColor;

typedef struct {
  char text[EVENT_MAX_LEN];
  uint8_t source;
  uint8_t color;
  uint8_t flags;
} EventEntry;

typedef struct {
  EventEntry history[EVENT_HISTORY_CAPACITY];
  size_t history_head;  // Index of the next slot to write
  size_t history_count; // Number of valid entries in history

  EventEntry queue[EVENT_QUEUE_CAPACITY];
  size_t queue_head;  // Index of oldest queued entry
  size_t queue_count; // Number of queued entries
} EventLog;

void event_log_init(EventLog *log);

// Queue a new event to be animated onto the screen.
// If the queue is full, the oldest queued entry is dropped to make room.
void event_log_enqueue(EventLog *log, EventSource source, EventColor color, const char *text);

// Pop the next queued event into `out` and append it to `history`.
// Returns false if the queue is empty.
bool event_log_pop_to_history(EventLog *log, EventEntry *out);

// Append directly to history without queueing (useful when restoring state).
void event_log_push_history(EventLog *log, EventSource source, EventColor color, const char *text);

// Returns the number of entries currently in history.
size_t event_log_history_count(const EventLog *log);

// Access history entries by age: index 0 is the newest entry,
// index (count - 1) is the oldest entry. Returns NULL if out of range.
const EventEntry *event_log_get_history(const EventLog *log, size_t age_index);

// Returns true if there are queued events waiting to animate in.
bool event_log_has_pending(const EventLog *log);

// Returns the newest entry matching `source` (and `color` when `match_color` is
// true, e.g. to separate EVENT_SOURCE_EXTERNAL plugins) across queue and history,
// or NULL if none exist. Useful for deduplicating repeated state on reload.
const EventEntry *event_log_last_from_source(const EventLog *log, EventSource source,
                                             EventColor color, bool match_color);
