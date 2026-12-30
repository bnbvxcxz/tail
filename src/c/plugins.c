#include "plugins.h"

#include <stdio.h>
#include <string.h>

static EventEmitFn s_emit = NULL;
static const AppConfig *s_cfg = NULL;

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
  if (s_emit == NULL) {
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

static void bt_plugin_init(EventEmitFn emit) {
  (void)emit;
  s_bt_initialized = false;
  s_last_connected = connection_service_peek_pebble_app_connection();
  s_bt_initialized = true;
  connection_service_subscribe((ConnectionHandlers){
    .pebble_app_connection_handler = bt_handler
  });
}

static void bt_plugin_deinit(void) {
  connection_service_unsubscribe();
}

/************************ Battery Plugin *****************************/

static uint8_t s_last_percent = 255;
static bool s_last_charging = false;
static bool s_last_plugged = false;
static bool s_batt_initialized = false;

static void emit_battery_state(BatteryChargeState charge) {
  if (s_emit == NULL) {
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

static void battery_plugin_init(EventEmitFn emit) {
  (void)emit;
  s_batt_initialized = false;
  emit_battery_state(battery_state_service_peek());
  battery_state_service_subscribe(emit_battery_state);
}

static void battery_plugin_deinit(void) {
  battery_state_service_unsubscribe();
}

/************************* Focus Plugin ******************************/

static void focus_handler(bool in_focus) {
  if (s_emit == NULL) {
    return;
  }
  s_emit(
    EVENT_SOURCE_FOCUS,
    EVENT_COLOR_MUTED,
    in_focus ? "app in" : "app out"
  );
}

static void focus_plugin_init(EventEmitFn emit) {
  (void)emit;
  app_focus_service_subscribe(focus_handler);
}

static void focus_plugin_deinit(void) {
  app_focus_service_unsubscribe();
}

/************************ Health Plugin ******************************/

#if defined(PBL_HEALTH)
#define HEALTH_STEP_MILESTONE 1000

static int s_last_milestone = -1;

static void check_step_milestone(EventEmitFn emit) {
  HealthMetric metric = HealthMetricStepCount;
  time_t start = time_start_of_today();
  time_t end = time(NULL);
  HealthServiceAccessibilityMask mask = health_service_metric_accessible(metric, start, end);
  if (!(mask & HealthServiceAccessibilityMaskAvailable)) {
    return;
  }

  int steps = (int)health_service_sum_today(metric);
  int milestone = steps / HEALTH_STEP_MILESTONE;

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

static void health_plugin_init(EventEmitFn emit) {
  (void)emit;
  s_last_milestone = -1;
  check_step_milestone(emit);
}

static void health_plugin_tick(struct tm *tick_time, TimeUnits units_changed, EventEmitFn emit) {
  (void)tick_time;
  (void)units_changed;
  check_step_milestone(emit);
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
  if (color_tuple != NULL && color_tuple->type == TUPLE_INT) {
    int32_t c = color_tuple->value->int32;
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
    .enabled = true,
    .tick = time_plugin_tick,
  },
  {
    .id = "quiet_time",
    .enabled = true,
    .init = quiet_time_plugin_init,
    .tick = quiet_time_plugin_tick,
  },
  {
    .id = "bluetooth",
    .enabled = true,
    .init = bt_plugin_init,
    .deinit = bt_plugin_deinit,
  },
  {
    .id = "battery",
    .enabled = true,
    .init = battery_plugin_init,
    .deinit = battery_plugin_deinit,
  },
  {
    .id = "focus",
    .enabled = true,
    .init = focus_plugin_init,
    .deinit = focus_plugin_deinit,
  },
#if defined(PBL_HEALTH)
  {
    .id = "health",
    .enabled = true,
    .init = health_plugin_init,
    .tick = health_plugin_tick,
  },
#endif
  {
    .id = "external",
    .enabled = true,
    .on_message = external_plugin_message,
  },
};

static const size_t s_plugin_count = sizeof(s_plugins) / sizeof(s_plugins[0]);

static void shared_tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  if (s_emit == NULL) {
    return;
  }
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (s_plugins[i].enabled && s_plugins[i].tick != NULL) {
      s_plugins[i].tick(tick_time, units_changed, s_emit);
    }
  }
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
}

void plugins_init(EventEmitFn emit, const AppConfig *cfg) {
  s_emit = emit;
  plugins_apply_config(cfg);
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (s_plugins[i].enabled && s_plugins[i].init != NULL) {
      s_plugins[i].init(emit);
    }
  }
  tick_timer_service_subscribe(MINUTE_UNIT, shared_tick_handler);
}

void plugins_deinit(void) {
  tick_timer_service_unsubscribe();
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (s_plugins[i].deinit != NULL) {
      s_plugins[i].deinit();
    }
  }
  s_emit = NULL;
  s_cfg = NULL;
}

bool plugins_handle_message(DictionaryIterator *iter) {
  if (s_emit == NULL) {
    return false;
  }
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (s_plugins[i].enabled && s_plugins[i].on_message != NULL) {
      if (s_plugins[i].on_message(iter, s_emit)) {
        return true;
      }
    }
  }
  return false;
}

bool plugins_set_enabled(const char *id, bool enabled) {
  if (id == NULL) {
    return false;
  }
  for (size_t i = 0; i < s_plugin_count; i++) {
    if (strcmp(s_plugins[i].id, id) == 0) {
      s_plugins[i].enabled = enabled;
      return true;
    }
  }
  return false;
}
