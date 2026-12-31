#include "plugins.h"

#include <stdio.h>
#include <string.h>

static EventEmitFn s_emit = NULL;
static const AppConfig *s_cfg = NULL;
static PluginTickFn s_on_tick = NULL;
static PluginBatteryFn s_on_battery = NULL;
static PluginConnectionFn s_on_connection = NULL;
static bool s_always_tick = false;
static bool s_visible = false;

static bool s_tick_subscribed = false;
static bool s_bt_subscribed = false;
static bool s_batt_subscribed = false;
#if defined(PBL_HEALTH)
static bool s_health_subscribed = false;
#endif

static bool s_bt_enabled = true;
static bool s_batt_enabled = false;
static bool s_focus_enabled = false;

static void emit_if_visible(EventSource source, EventColor color, const char *text) {
  if (!s_visible || s_emit == NULL) {
    return;
  }
  s_emit(source, color, text);
}

/************************* Time Plugin *******************************/

static bool use_24h_time(void) {
  if (s_cfg != NULL) {
    if (s_cfg->time_mode == TIME_MODE_12H) {
      return false;
    }
    if (s_cfg->time_mode == TIME_MODE_24H) {
      return true;
    }
  }
  return clock_is_24h_style();
}

static void time_emit(struct tm *tick_time, EventEmitFn emit) {
  char buff[EVENT_MAX_LEN];
  if (use_24h_time()) {
    strftime(buff, sizeof(buff), "clk %H:%M", tick_time);
  } else {
    char raw[16];
    strftime(raw, sizeof(raw), "%I:%M %p", tick_time);
    const char *start = (raw[0] == '0') ? raw + 1 : raw;
    snprintf(buff, sizeof(buff), "clk %s", start);
  }
  emit(EVENT_SOURCE_TIME, EVENT_COLOR_TIME, buff);
}

static void time_plugin_tick(struct tm *tick_time, TimeUnits units_changed, EventEmitFn emit) {
  (void)units_changed;
  uint8_t interval = (s_cfg != NULL && s_cfg->time_interval > 0) ? s_cfg->time_interval : 1;
  if (interval > 1 && (tick_time->tm_min % interval) != 0) {
    return;
  }
  time_emit(tick_time, emit);
}

/*********************** Quiet Time Plugin ***************************/

static bool s_last_quiet_time = false;

static void quiet_time_plugin_init(EventEmitFn emit) {
  s_last_quiet_time = quiet_time_is_active();
  if (s_last_quiet_time) {
    emit(EVENT_SOURCE_QUIET_TIME, EVENT_COLOR_INFO, "qt  on");
  }
}

static void quiet_time_plugin_resume(void) {
  s_last_quiet_time = quiet_time_is_active();
}

static void quiet_time_plugin_tick(struct tm *tick_time, TimeUnits units_changed, EventEmitFn emit) {
  (void)tick_time;
  (void)units_changed;
  bool active = quiet_time_is_active();
  if (active != s_last_quiet_time) {
    s_last_quiet_time = active;
    emit(EVENT_SOURCE_QUIET_TIME, EVENT_COLOR_INFO, active ? "qt  on" : "qt  off");
  }
}

/*********************** Bluetooth Plugin ****************************/

static bool s_last_connected = false;
static bool s_bt_initialized = false;

static void bt_handler(bool connected) {
  if (s_on_connection != NULL) {
    s_on_connection(connected);
  }
  if (!s_bt_enabled || !s_visible || s_emit == NULL) {
    s_last_connected = connected;
    s_bt_initialized = true;
    return;
  }
  bool should_vibrate = (s_cfg == NULL || s_cfg->vibrate_on_bt);
  if (s_bt_initialized && s_last_connected != connected && should_vibrate) {
    vibes_short_pulse();
  }
  if (!s_bt_initialized || s_last_connected != connected) {
    s_last_connected = connected;
    s_bt_initialized = true;
    s_emit(
      EVENT_SOURCE_BLUETOOTH,
      connected ? EVENT_COLOR_GOOD : EVENT_COLOR_ALERT,
      connected ? "bt  up" : "bt  down"
    );
  }
}

static void sync_bt_subscription(bool need_sub) {
  if (need_sub && !s_bt_subscribed) {
    bool connected = connection_service_peek_pebble_app_connection();
    s_last_connected = connected;
    s_bt_initialized = true;
    if (s_on_connection != NULL) {
      s_on_connection(connected);
    }
    connection_service_subscribe((ConnectionHandlers){
      .pebble_app_connection_handler = bt_handler
    });
    s_bt_subscribed = true;
  } else if (!need_sub && s_bt_subscribed) {
    connection_service_unsubscribe();
    s_bt_subscribed = false;
  }
}

/************************ Battery Plugin *****************************/

static uint8_t s_last_percent = 255;
static bool s_last_charging = false;
static bool s_last_plugged = false;
static bool s_batt_initialized = false;

static void emit_battery_state(BatteryChargeState charge) {
  if (s_on_battery != NULL) {
    s_on_battery(charge);
  }
  if (!s_batt_enabled || !s_visible || s_emit == NULL) {
    s_last_percent = charge.charge_percent;
    s_last_charging = charge.is_charging;
    s_last_plugged = charge.is_plugged;
    s_batt_initialized = true;
    return;
  }

  if (!s_batt_initialized || charge.charge_percent != s_last_percent) {
    char buff[EVENT_MAX_LEN];
    EventColor color = EVENT_COLOR_DEFAULT;
    if (charge.charge_percent <= 20) {
      color = EVENT_COLOR_ALERT;
    } else if (charge.charge_percent <= 40) {
      color = EVENT_COLOR_WARN;
    }
    snprintf(buff, sizeof(buff), "bat %d%%", charge.charge_percent);
    s_emit(EVENT_SOURCE_BATTERY, color, buff);
    s_last_percent = charge.charge_percent;
  }

  if (s_batt_initialized && charge.is_charging != s_last_charging) {
    s_emit(
      EVENT_SOURCE_BATTERY,
      charge.is_charging ? EVENT_COLOR_GOOD : EVENT_COLOR_MUTED,
      charge.is_charging ? "bat chg" : "bat dis"
    );
  }
  s_last_charging = charge.is_charging;

  if (s_batt_initialized && charge.is_plugged != s_last_plugged) {
    s_emit(
      EVENT_SOURCE_BATTERY,
      charge.is_plugged ? EVENT_COLOR_INFO : EVENT_COLOR_MUTED,
      charge.is_plugged ? "bat ac" : "bat off"
    );
  }
  s_last_plugged = charge.is_plugged;
  s_batt_initialized = true;
}

static void sync_batt_subscription(bool need_sub, bool emit_initial) {
  if (need_sub && !s_batt_subscribed) {
    BatteryChargeState charge = battery_state_service_peek();
    if (s_on_battery != NULL) {
      s_on_battery(charge);
    }
    if (emit_initial && s_batt_enabled && s_visible && !s_batt_initialized) {
      emit_battery_state(charge);
    } else {
      s_last_percent = charge.charge_percent;
      s_last_charging = charge.is_charging;
      s_last_plugged = charge.is_plugged;
      s_batt_initialized = true;
    }
    battery_state_service_subscribe(emit_battery_state);
    s_batt_subscribed = true;
  } else if (!need_sub && s_batt_subscribed) {
    battery_state_service_unsubscribe();
    s_batt_subscribed = false;
  }
}

/************************ Health Plugin ******************************/

#if defined(PBL_HEALTH)
#define HEALTH_STEP_MILESTONE 1000

static int s_last_milestone = -1;

static int read_step_milestone(void) {
  HealthMetric metric = HealthMetricStepCount;
  time_t start = time_start_of_today();
  time_t end = time(NULL);
  HealthServiceAccessibilityMask mask = health_service_metric_accessible(metric, start, end);
  if (!(mask & HealthServiceAccessibilityMaskAvailable)) {
    return -1;
  }
  int steps = (int)health_service_sum_today(metric);
  return steps / HEALTH_STEP_MILESTONE;
}

static void check_step_milestone(EventEmitFn emit) {
  int milestone = read_step_milestone();
  if (milestone < 0) {
    return;
  }

  if (s_last_milestone < 0) {
    s_last_milestone = milestone;
    return;
  }

  if (milestone > s_last_milestone) {
    s_last_milestone = milestone;
    char buff[EVENT_MAX_LEN];
    snprintf(buff, sizeof(buff), "stp %d", milestone * HEALTH_STEP_MILESTONE);
    emit(EVENT_SOURCE_HEALTH, EVENT_COLOR_GOOD, buff);
  } else if (milestone < s_last_milestone) {
    // Midnight rollover
    s_last_milestone = milestone;
  }
}

static void health_event_handler(HealthEventType event, void *context) {
  (void)context;
  if (!s_visible || s_emit == NULL) {
    return;
  }
  if (event == HealthEventSignificantUpdate) {
    check_step_milestone(emit_if_visible);
  }
}

static void sync_health_subscription(bool need_sub) {
  if (need_sub && !s_health_subscribed) {
    int milestone = read_step_milestone();
    if (milestone >= 0) {
      s_last_milestone = milestone;
    }
    health_service_events_subscribe(health_event_handler, NULL);
    s_health_subscribed = true;
  } else if (!need_sub && s_health_subscribed) {
    health_service_events_unsubscribe();
    s_health_subscribed = false;
  }
}
#endif

/******************* External / AppMessage Plugin ********************/

static bool external_plugin_message(DictionaryIterator *iter, EventEmitFn emit) {
  Tuple *text_tuple = dict_find(iter, MESSAGE_KEY_EVENT_TEXT);
  if (text_tuple == NULL || text_tuple->type != TUPLE_CSTRING) {
    return false;
  }

  EventColor color = EVENT_COLOR_ACCENT;
  Tuple *color_tuple = dict_find(iter, MESSAGE_KEY_EVENT_COLOR);
  if (color_tuple != NULL) {
    int32_t c = -1;
    if (color_tuple->type == TUPLE_INT) {
      if (color_tuple->length == 1) {
        c = color_tuple->value->int8;
      } else if (color_tuple->length == 2) {
        c = color_tuple->value->int16;
      } else if (color_tuple->length == 4) {
        c = color_tuple->value->int32;
      }
    } else if (color_tuple->type == TUPLE_UINT) {
      if (color_tuple->length == 1) {
        c = (int32_t)color_tuple->value->uint8;
      } else if (color_tuple->length == 2) {
        c = (int32_t)color_tuple->value->uint16;
      } else if (color_tuple->length == 4) {
        c = (int32_t)color_tuple->value->uint32;
      }
    }
    if (c >= EVENT_COLOR_DEFAULT && c <= EVENT_COLOR_ACCENT) {
      color = (EventColor)c;
    }
  }

  emit(EVENT_SOURCE_EXTERNAL, color, text_tuple->value->cstring);
  return true;
}

/************************ Plugin Registry ****************************/

// Add new C plugins here. Each plugin receives the shared `emit` callback
// and optional tick/message hooks.
static EventPlugin s_plugins[] = {
  {
    .id = "time",
    .enabled = false,
    .tick = time_plugin_tick,
  },
  {
    .id = "quiet_time",
    .enabled = true,
    .init = quiet_time_plugin_init,
    .resume = quiet_time_plugin_resume,
    .tick = quiet_time_plugin_tick,
  },
  {
    .id = "bluetooth",
    .enabled = true,
  },
  {
    .id = "battery",
    .enabled = false,
  },
  {
    .id = "focus",
    .enabled = false,
  },
#if defined(PBL_HEALTH)
  {
    .id = "health",
    .enabled = true,
  },
#endif
  {
    .id = "external",
    .enabled = true,
    .on_message = external_plugin_message,
  },
};

static const size_t s_plugin_count = sizeof(s_plugins) / sizeof(s_plugins[0]);

static bool is_plugin_enabled(const char *id) {
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (strcmp(s_plugins[i].id, id) == 0) {
      return s_plugins[i].enabled;
    }
  }
  return false;
}

static void shared_tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  if (!s_visible || s_emit == NULL) {
    return;
  }
  if (s_on_tick != NULL) {
    s_on_tick(tick_time, units_changed);
  }
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (s_plugins[i].enabled && s_plugins[i].tick != NULL) {
      s_plugins[i].tick(tick_time, units_changed, emit_if_visible);
    }
  }
}

static bool any_tick_needed(void) {
  if (s_always_tick) {
    return true;
  }
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (s_plugins[i].enabled && s_plugins[i].tick != NULL) {
      return true;
    }
  }
  return false;
}

static void sync_subscriptions(bool emit_initial) {
  bool need_tick = s_visible && any_tick_needed();
  if (need_tick && !s_tick_subscribed) {
    tick_timer_service_subscribe(MINUTE_UNIT, shared_tick_handler);
    s_tick_subscribed = true;
  } else if (!need_tick && s_tick_subscribed) {
    tick_timer_service_unsubscribe();
    s_tick_subscribed = false;
  }

  s_bt_enabled = is_plugin_enabled("bluetooth");
  s_batt_enabled = is_plugin_enabled("battery");
  s_focus_enabled = is_plugin_enabled("focus");

  sync_bt_subscription(s_visible && (s_bt_enabled || s_on_connection != NULL));
  sync_batt_subscription(s_visible && (s_batt_enabled || s_on_battery != NULL), emit_initial);
#if defined(PBL_HEALTH)
  sync_health_subscription(s_visible && is_plugin_enabled("health"));
#endif
}

void plugins_set_tick_hook(PluginTickFn on_tick) {
  s_on_tick = on_tick;
}

void plugins_set_status_hooks(PluginBatteryFn on_battery, PluginConnectionFn on_connection) {
  s_on_battery = on_battery;
  s_on_connection = on_connection;
  if (s_emit != NULL) {
    sync_subscriptions(false);
  }
}

void plugins_set_always_tick(bool always_tick) {
  if (s_always_tick == always_tick) {
    return;
  }
  s_always_tick = always_tick;
  if (s_emit != NULL) {
    sync_subscriptions(false);
  }
}

static bool plugins_set_enabled(const char *id, bool enabled) {
  if (id == NULL) {
    return false;
  }
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (strcmp(s_plugins[i].id, id) == 0) {
      bool was_enabled = s_plugins[i].enabled;
      s_plugins[i].enabled = enabled;
      if (s_visible && s_emit != NULL && was_enabled != enabled) {
        if (enabled && s_plugins[i].resume != NULL) {
          s_plugins[i].resume();
        } else if (!enabled && s_plugins[i].deinit != NULL) {
          s_plugins[i].deinit();
        }
      }
      return true;
    }
  }
  return false;
}

void plugins_apply_config(const AppConfig *cfg) {
  if (cfg == NULL) {
    return;
  }
  s_cfg = cfg;
  plugins_set_enabled("time", cfg->enable_time);
  plugins_set_enabled("quiet_time", cfg->enable_quiet_time);
  plugins_set_enabled("bluetooth", cfg->enable_bluetooth);
  plugins_set_enabled("battery", cfg->enable_battery);
  plugins_set_enabled("focus", cfg->enable_focus);
  plugins_set_enabled("health", cfg->enable_health);
  if (s_emit != NULL) {
    sync_subscriptions(false);
  }
}

void plugins_init(EventEmitFn emit, const AppConfig *cfg) {
  s_emit = NULL;
  s_visible = true;
  s_bt_initialized = false;
  s_batt_initialized = false;
#if defined(PBL_HEALTH)
  s_last_milestone = -1;
#endif
  plugins_apply_config(cfg);
  s_emit = emit;
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (s_plugins[i].enabled && s_plugins[i].init != NULL) {
      s_plugins[i].init(emit_if_visible);
    }
  }
  sync_subscriptions(true);
}

void plugins_set_visible(bool visible) {
  if (s_visible == visible || s_emit == NULL) {
    return;
  }
  s_visible = visible;
  if (visible) {
    for (size_t i = 0; i < s_plugin_count; i++) {
      if (s_plugins[i].enabled && s_plugins[i].resume != NULL) {
        s_plugins[i].resume();
      }
    }
  }
  sync_subscriptions(false);
}

void plugins_notify_focus(bool in_focus) {
  if (!s_focus_enabled || s_emit == NULL) {
    return;
  }
  if (in_focus && s_visible) {
    s_emit(EVENT_SOURCE_FOCUS, EVENT_COLOR_MUTED, "app in");
  }
}

void plugins_deinit(void) {
  s_visible = false;
  if (s_tick_subscribed) {
    tick_timer_service_unsubscribe();
    s_tick_subscribed = false;
  }
  sync_bt_subscription(false);
  sync_batt_subscription(false, false);
#if defined(PBL_HEALTH)
  sync_health_subscription(false);
#endif
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (s_plugins[i].deinit != NULL) {
      s_plugins[i].deinit();
    }
  }
  s_emit = NULL;
  s_cfg = NULL;
  s_on_tick = NULL;
  s_on_battery = NULL;
  s_on_connection = NULL;
  s_always_tick = false;
}

bool plugins_handle_message(DictionaryIterator *iter) {
  if (!s_visible || s_emit == NULL) {
    return false;
  }
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (s_plugins[i].enabled && s_plugins[i].on_message != NULL) {
      if (s_plugins[i].on_message(iter, emit_if_visible)) {
        return true;
      }
    }
  }
  return false;
}

