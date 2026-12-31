#include "config.h"

#include <string.h>

void app_config_defaults(AppConfig *cfg) {
  memset(cfg, 0, sizeof(*cfg));
  cfg->magic = APP_CONFIG_MAGIC;
  cfg->version = APP_CONFIG_VERSION;
  cfg->theme_mode = THEME_DARK;
  cfg->dark_start_hour = 20;
  cfg->light_start_hour = 7;
  cfg->font_size = FONT_SIZE_NORMAL;
  cfg->vibrate_on_bt = true;
  cfg->auto_marquee = false;
  cfg->slide_animation = true;
  cfg->time_mode = TIME_MODE_SYSTEM;
  cfg->time_interval = 1;
  cfg->enable_time = false;
  cfg->enable_quiet_time = true;
  cfg->enable_bluetooth = true;
  cfg->enable_battery = false;
  cfg->enable_focus = false;
  cfg->enable_health = true;
}

void app_config_sanitize(AppConfig *cfg) {
  cfg->magic = APP_CONFIG_MAGIC;
  cfg->version = APP_CONFIG_VERSION;
  if (cfg->theme_mode > THEME_AUTO) {
    cfg->theme_mode = THEME_DARK;
  }
  if (cfg->dark_start_hour > 23) {
    cfg->dark_start_hour = 20;
  }
  if (cfg->light_start_hour > 23) {
    cfg->light_start_hour = 7;
  }
  if (cfg->font_size > FONT_SIZE_XL) {
    cfg->font_size = FONT_SIZE_NORMAL;
  }
  if (cfg->time_mode > TIME_MODE_24H) {
    cfg->time_mode = TIME_MODE_SYSTEM;
  }
  if (cfg->time_interval != 1 && cfg->time_interval != 5 &&
      cfg->time_interval != 15 && cfg->time_interval != 30) {
    cfg->time_interval = 1;
  }
}

bool app_config_is_valid(const AppConfig *cfg) {
  return cfg->magic == APP_CONFIG_MAGIC && cfg->version == APP_CONFIG_VERSION;
}

bool app_config_is_dark_at_hour(const AppConfig *cfg, int hour) {
  if (cfg == NULL) {
    return true;
  }
  if (cfg->theme_mode == THEME_DARK) {
    return true;
  }
  if (cfg->theme_mode == THEME_LIGHT) {
    return false;
  }
  // THEME_AUTO: handle both overnight (e.g. 20 -> 7) and same-day (e.g. 9 -> 17).
  int ds = cfg->dark_start_hour;
  int ls = cfg->light_start_hour;
  if (ds == ls) {
    return true;
  }
  if (ds > ls) {
    return (hour >= ds || hour < ls);
  }
  return (hour >= ds && hour < ls);
}
