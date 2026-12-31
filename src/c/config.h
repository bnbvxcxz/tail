#pragma once

#include <stdbool.h>
#include <stdint.h>

#define APP_CONFIG_MAGIC 0x45434647UL // 'ECFG'
#define APP_CONFIG_VERSION 6

typedef enum {
  TIME_MODE_SYSTEM = 0,
  TIME_MODE_12H = 1,
  TIME_MODE_24H = 2,
} TimeFormatMode;

typedef enum {
  THEME_DARK = 0,
  THEME_LIGHT = 1,
  THEME_AUTO = 2,
} ThemeMode;

typedef enum {
  FONT_SIZE_SMALL = 0,  // Custom Terminus 12
  FONT_SIZE_NORMAL = 1, // Custom Terminus 15
  FONT_SIZE_LARGE = 2,  // Gothic 18
  FONT_SIZE_XL = 3,     // Gothic 24
} FontSizeMode;

typedef struct {
  uint32_t magic;
  uint8_t version;
  uint8_t theme_mode;       // ThemeMode
  uint8_t dark_start_hour;  // 0..23 (for THEME_AUTO)
  uint8_t light_start_hour; // 0..23 (for THEME_AUTO)
  uint8_t font_size;        // FontSizeMode
  bool vibrate_on_bt;
  bool auto_marquee;
  bool slide_animation;
  uint8_t time_mode;        // TimeFormatMode
  uint8_t time_interval;    // 1, 5, 15, 30
  bool enable_time;
  bool enable_quiet_time;
  bool enable_bluetooth;
  bool enable_battery;
  bool enable_focus;
  bool enable_health;
} AppConfig;

void app_config_defaults(AppConfig *cfg);
void app_config_sanitize(AppConfig *cfg);
bool app_config_is_valid(const AppConfig *cfg);
bool app_config_is_dark_at_hour(const AppConfig *cfg, int hour);
