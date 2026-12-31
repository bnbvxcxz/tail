#pragma once

#include <pebble.h>
#include <stdbool.h>
#include "config.h"
#include "event_log.h"

typedef void (*EventEmitFn)(EventSource source, EventColor color, const char *text);
typedef void (*PluginTickFn)(struct tm *tick_time, TimeUnits units_changed);
typedef void (*PluginBatteryFn)(BatteryChargeState charge);
typedef void (*PluginConnectionFn)(bool connected);

typedef struct {
  const char *id;
  bool enabled;
  void (*init)(EventEmitFn emit);
  void (*resume)(void);
  void (*deinit)(void);
  void (*tick)(struct tm *tick_time, TimeUnits units_changed, EventEmitFn emit);
  bool (*on_message)(DictionaryIterator *iter, EventEmitFn emit);
} EventPlugin;

// Initialize all enabled plugins and subscribe shared system services.
void plugins_init(EventEmitFn emit, const AppConfig *cfg);

// Optional hook invoked on every minute tick while visible.
void plugins_set_tick_hook(PluginTickFn on_tick);

// Optional hooks for live battery/connection status (e.g. a watchface header).
// Setting a hook keeps that underlying system service subscribed while visible
// even if the corresponding log plugin is disabled.
void plugins_set_status_hooks(PluginBatteryFn on_battery, PluginConnectionFn on_connection);

// Keep tick_timer_service subscribed while visible even if no tick plugin is enabled.
void plugins_set_always_tick(bool always_tick);

// Apply updated runtime config flags to plugins without tearing down the UI.
void plugins_apply_config(const AppConfig *cfg);

// Pause or resume plugin services when watchface visibility changes.
void plugins_set_visible(bool visible);

// Emit a focus event if the focus plugin is enabled.
void plugins_notify_focus(bool in_focus);

// Unsubscribe system services and deinitialize all plugins.
void plugins_deinit(void);

// Forward an incoming AppMessage dictionary to plugins until one handles it.
bool plugins_handle_message(DictionaryIterator *iter);

// Enable or disable a plugin by id at runtime.
bool plugins_set_enabled(const char *id, bool enabled);
