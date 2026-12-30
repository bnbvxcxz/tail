#pragma once

#include <pebble.h>
#include <stdbool.h>
#include "config.h"
#include "event_log.h"

typedef void (*EventEmitFn)(EventSource source, EventColor color, const char *text);

typedef struct {
  const char *id;
  bool enabled;
  void (*init)(EventEmitFn emit);
  void (*deinit)(void);
  void (*tick)(struct tm *tick_time, TimeUnits units_changed, EventEmitFn emit);
  bool (*on_message)(DictionaryIterator *iter, EventEmitFn emit);
} EventPlugin;

// Initialize all enabled plugins and subscribe shared system services.
void plugins_init(EventEmitFn emit, const AppConfig *cfg);

// Apply updated runtime config flags to plugins without tearing down the UI.
void plugins_apply_config(const AppConfig *cfg);

// Unsubscribe system services and deinitialize all plugins.
void plugins_deinit(void);

// Forward an incoming AppMessage dictionary to plugins until one handles it.
bool plugins_handle_message(DictionaryIterator *iter);

// Enable or disable a plugin by id at runtime.
bool plugins_set_enabled(const char *id, bool enabled);
