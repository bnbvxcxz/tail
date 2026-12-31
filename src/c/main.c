#include <pebble.h>
#include "config.h"
#include "event_log.h"
#include "plugins.h"

#define ANIMATION_DURATION_MS 220

#if defined(PBL_PLATFORM_EMERY)
  #define NORMAL_LINE_HEIGHT 16
  #define NORMAL_LINE_BOX_HEIGHT 20
  #define HEADER_HEIGHT 50
  #define TOP_PAD 2
  #define BOTTOM_PAD 6
#elif defined(PBL_ROUND)
  #define NORMAL_LINE_HEIGHT 15
  #define NORMAL_LINE_BOX_HEIGHT 19
  #define HEADER_HEIGHT 52
  #define TOP_PAD 2
  #define BOTTOM_PAD 6
#else
  #define NORMAL_LINE_HEIGHT 15
  #define NORMAL_LINE_BOX_HEIGHT 19
  #define HEADER_HEIGHT 44
  #define TOP_PAD 2
  #define BOTTOM_PAD 4
#endif

#define H_PAD PBL_IF_ROUND_ELSE(18, 6)

#define PERSIST_MAGIC 0x45564E54UL
#define PERSIST_VERSION 3
#define PERSIST_KEY_META 100
#define PERSIST_KEY_CHUNK_BASE 101
#define PERSIST_KEY_CONFIG 200
#define PERSIST_ENTRIES_PER_CHUNK 2
#define PERSIST_CHUNK_COUNT ((EVENT_HISTORY_CAPACITY + PERSIST_ENTRIES_PER_CHUNK - 1) / PERSIST_ENTRIES_PER_CHUNK)

#define MARQUEE_START_PAUSE_MS 600
#define MARQUEE_END_PAUSE_MS 1200
#define MARQUEE_TICK_MS 120

#if defined(PBL_PLATFORM_APLITE)
  #define APPMESSAGE_INBOX_SIZE 256
#else
  #define APPMESSAGE_INBOX_SIZE 512
#endif
#define APPMESSAGE_OUTBOX_SIZE 64

typedef struct {
  uint32_t magic;
  uint8_t version;
  uint8_t count;
  uint8_t head;
  uint8_t reserved;
} PersistMeta;

static Window *s_window;
static Layer *s_header_layer;
static Layer *s_events_layer;
static Layer *s_marquee_layer;
static GFont s_custom_font_small = NULL;
static GFont s_custom_font = NULL;
static GFont s_font = NULL;
static GFont s_header_font;
static GFont s_header_meta_font;
static BatteryChargeState s_header_batt;
static bool s_header_connected = false;
static int16_t s_line_height = NORMAL_LINE_HEIGHT;
static int16_t s_line_box_height = NORMAL_LINE_BOX_HEIGHT;
static bool s_is_dark = true;
static bool s_visible = false;
static bool s_tap_subscribed = false;
static uint16_t s_dirty_chunk_mask = 0;
static EventLog s_log;
static AppConfig s_config;

static Animation *s_anim = NULL;
static AnimationImplementation s_anim_impl;
static int16_t s_scroll_offset = 0;

typedef enum {
  MARQUEE_PAUSE_START = 0,
  MARQUEE_SCROLL,
  MARQUEE_PAUSE_END,
} MarqueePhase;

static AppTimer *s_marquee_timer = NULL;
static MarqueePhase s_marquee_phase = MARQUEE_PAUSE_START;
static int s_marquee_age = -1;
static int16_t s_marquee_offset = 0;
static int16_t s_marquee_overflow = 0;
static int16_t s_marquee_text_w = 0;
static size_t s_marquee_body_offset = 0;
static int16_t s_marquee_prefix_w = 0;

/************************** Theme & Font *****************************/

static void refresh_theme(void) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  int hour = (t != NULL) ? t->tm_hour : 12;
  s_is_dark = app_config_is_dark_at_hour(&s_config, hour);
}

static void apply_font_size(void) {
  switch (s_config.font_size) {
    case FONT_SIZE_SMALL:
      if (s_custom_font != NULL) {
        fonts_unload_custom_font(s_custom_font);
        s_custom_font = NULL;
      }
      if (s_custom_font_small == NULL) {
        s_custom_font_small = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_12));
      }
      s_font = s_custom_font_small;
      s_line_height = 12;
      s_line_box_height = 16;
      break;
    case FONT_SIZE_LARGE:
      if (s_custom_font_small != NULL) {
        fonts_unload_custom_font(s_custom_font_small);
        s_custom_font_small = NULL;
      }
      if (s_custom_font != NULL) {
        fonts_unload_custom_font(s_custom_font);
        s_custom_font = NULL;
      }
      s_font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
      s_line_height = 18;
      s_line_box_height = 22;
      break;
    case FONT_SIZE_XL:
      if (s_custom_font_small != NULL) {
        fonts_unload_custom_font(s_custom_font_small);
        s_custom_font_small = NULL;
      }
      if (s_custom_font != NULL) {
        fonts_unload_custom_font(s_custom_font);
        s_custom_font = NULL;
      }
      s_font = fonts_get_system_font(FONT_KEY_GOTHIC_24);
      s_line_height = 24;
      s_line_box_height = 28;
      break;
    case FONT_SIZE_NORMAL:
    default:
      if (s_custom_font_small != NULL) {
        fonts_unload_custom_font(s_custom_font_small);
        s_custom_font_small = NULL;
      }
      if (s_custom_font == NULL) {
        s_custom_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_14));
      }
      s_font = s_custom_font;
      s_line_height = NORMAL_LINE_HEIGHT;
      s_line_box_height = NORMAL_LINE_BOX_HEIGHT;
      break;
  }
}

static int16_t marquee_step_px(void) {
  switch (s_config.font_size) {
    case FONT_SIZE_SMALL:
      return 3;
    case FONT_SIZE_LARGE:
      return 5;
    case FONT_SIZE_XL:
      return 6;
    case FONT_SIZE_NORMAL:
    default:
      return 4;
  }
}

static GFont font_for_entry(const EventEntry *entry) {
  if (entry != NULL &&
      (s_config.font_size == FONT_SIZE_NORMAL || s_config.font_size == FONT_SIZE_SMALL) &&
      (entry->flags & EVENT_FLAG_NON_ASCII) != 0) {
    return fonts_get_system_font(FONT_KEY_GOTHIC_14);
  }
  return s_font;
}

static uint32_t entry_bucket(const EventEntry *entry) {
  return (entry->source == EVENT_SOURCE_EXTERNAL)
    ? (16u + (entry->color & 0x0Fu))
    : (entry->source & 0x0Fu);
}

/************************** Color Mapping ****************************/

static GColor bg_color(void) {
  return s_is_dark ? GColorBlack : GColorWhite;
}

static GColor color_for_event(EventColor color) {
#if defined(PBL_COLOR)
  if (s_is_dark) {
    switch (color) {
      case EVENT_COLOR_TIME:
        return GColorWhite;
      case EVENT_COLOR_GOOD:
        return GColorBrightGreen;
      case EVENT_COLOR_WARN:
        return GColorChromeYellow;
      case EVENT_COLOR_ALERT:
        return GColorSunsetOrange;
      case EVENT_COLOR_INFO:
        return GColorPictonBlue;
      case EVENT_COLOR_MUTED:
        return GColorDarkGray;
      case EVENT_COLOR_ACCENT:
        return GColorCyan;
      case EVENT_COLOR_DEFAULT:
      default:
        return GColorWhite;
    }
  } else {
    switch (color) {
      case EVENT_COLOR_TIME:
        return GColorBlack;
      case EVENT_COLOR_GOOD:
        return GColorDarkGreen;
      case EVENT_COLOR_WARN:
        return GColorWindsorTan;
      case EVENT_COLOR_ALERT:
        return GColorDarkCandyAppleRed;
      case EVENT_COLOR_INFO:
        return GColorDukeBlue;
      case EVENT_COLOR_MUTED:
        return GColorDarkGray;
      case EVENT_COLOR_ACCENT:
        return GColorCobaltBlue;
      case EVENT_COLOR_DEFAULT:
      default:
        return GColorBlack;
    }
  }
#else
  (void)color;
  return s_is_dark ? GColorWhite : GColorBlack;
#endif
}

/************************** Persistence ******************************/

static void config_load(void) {
  app_config_defaults(&s_config);
  AppConfig stored;
  if (persist_read_data(PERSIST_KEY_CONFIG, &stored, sizeof(stored)) == (int)sizeof(stored)) {
    if (app_config_is_valid(&stored)) {
      app_config_sanitize(&stored);
      s_config = stored;
    }
  }
}

static void config_save(void) {
  persist_write_data(PERSIST_KEY_CONFIG, &s_config, sizeof(s_config));
}

static void mark_latest_history_chunk_dirty(void) {
  size_t slot = (s_log.history_head + EVENT_HISTORY_CAPACITY - 1) % EVENT_HISTORY_CAPACITY;
  s_dirty_chunk_mask |= (uint16_t)(1u << (slot / PERSIST_ENTRIES_PER_CHUNK));
}

static void history_save(void) {
  if (s_dirty_chunk_mask == 0) {
    return;
  }
  PersistMeta meta = {
    .magic = PERSIST_MAGIC,
    .version = PERSIST_VERSION,
    .count = (uint8_t)s_log.history_count,
    .head = (uint8_t)s_log.history_head,
    .reserved = 0,
  };
  persist_write_data(PERSIST_KEY_META, &meta, sizeof(meta));

  // Persist ring buffer slots directly, rewriting only dirty chunks.
  for (size_t c = 0; c < PERSIST_CHUNK_COUNT; c++) {
    if ((s_dirty_chunk_mask & (uint16_t)(1u << c)) == 0) {
      continue;
    }
    size_t start_slot = c * PERSIST_ENTRIES_PER_CHUNK;
    size_t n = EVENT_HISTORY_CAPACITY - start_slot;
    if (n > PERSIST_ENTRIES_PER_CHUNK) {
      n = PERSIST_ENTRIES_PER_CHUNK;
    }
    persist_write_data(
      PERSIST_KEY_CHUNK_BASE + (uint32_t)c,
      &s_log.history[start_slot],
      n * sizeof(EventEntry)
    );
  }
  s_dirty_chunk_mask = 0;
}

static void history_load(void) {
  PersistMeta meta;
  if (persist_read_data(PERSIST_KEY_META, &meta, sizeof(meta)) != (int)sizeof(meta)) {
    return;
  }
  if (meta.magic != PERSIST_MAGIC || meta.version != PERSIST_VERSION) {
    return;
  }
  if (meta.count > EVENT_HISTORY_CAPACITY || meta.head >= EVENT_HISTORY_CAPACITY) {
    return;
  }

  for (size_t c = 0; c < PERSIST_CHUNK_COUNT; c++) {
    size_t start_slot = c * PERSIST_ENTRIES_PER_CHUNK;
    if (meta.count < EVENT_HISTORY_CAPACITY && start_slot >= meta.count) {
      break;
    }
    size_t n = EVENT_HISTORY_CAPACITY - start_slot;
    if (n > PERSIST_ENTRIES_PER_CHUNK) {
      n = PERSIST_ENTRIES_PER_CHUNK;
    }
    int expected = (int)(n * sizeof(EventEntry));
    int bytes = persist_read_data(
      PERSIST_KEY_CHUNK_BASE + (uint32_t)c,
      &s_log.history[start_slot],
      (size_t)expected
    );
    if (bytes != expected) {
      event_log_init(&s_log);
      return;
    }
    for (size_t i = 0; i < n; i++) {
      s_log.history[start_slot + i].text[EVENT_MAX_LEN - 1] = '\0';
    }
  }
  s_log.history_count = meta.count;
  s_log.history_head = meta.head;
  s_dirty_chunk_mask = 0;
}

/************************** Header Bar *******************************/

static bool header_use_24h(void) {
  if (s_config.time_mode == TIME_MODE_12H) {
    return false;
  }
  if (s_config.time_mode == TIME_MODE_24H) {
    return true;
  }
  return clock_is_24h_style();
}

static void header_layer_update(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, bg_color());
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  // Clock on the left (blocky LECO font).
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  char time_buf[16];
  if (t != NULL) {
#if defined(PBL_PLATFORM_EMERY)
    if (header_use_24h()) {
      strftime(time_buf, sizeof(time_buf), "%H:%M", t);
    } else {
      char raw[16];
      strftime(raw, sizeof(raw), "%I:%M %p", t);
      const char *start = (raw[0] == '0') ? raw + 1 : raw;
      snprintf(time_buf, sizeof(time_buf), "%s", start);
    }
#else
    if (header_use_24h()) {
      strftime(time_buf, sizeof(time_buf), "%H:%M", t);
    } else {
      char raw[16];
      strftime(raw, sizeof(raw), "%I:%M", t);
      const char *start = (raw[0] == '0') ? raw + 1 : raw;
      snprintf(time_buf, sizeof(time_buf), "%s", start);
    }
#endif
  } else {
    snprintf(time_buf, sizeof(time_buf), "--:--");
  }

  int16_t clock_y = 2;
#if defined(PBL_PLATFORM_EMERY)
  clock_y = 4;
#elif defined(PBL_ROUND)
  clock_y = 8;
#endif
  graphics_context_set_text_color(ctx, color_for_event(EVENT_COLOR_TIME));
  graphics_draw_text(
    ctx,
    time_buf,
    s_header_font,
    GRect(H_PAD, clock_y, bounds.size.w - (2 * H_PAD) - 56, bounds.size.h - clock_y),
    GTextOverflowModeTrailingEllipsis,
    GTextAlignmentLeft,
    NULL
  );

  // Battery % + BT status dot on the right (cached via plugin status hooks).
  BatteryChargeState batt = s_header_batt;
  bool connected = s_header_connected;

  EventColor batt_color = EVENT_COLOR_MUTED;
  if (batt.is_charging) {
    batt_color = EVENT_COLOR_GOOD;
  } else if (batt.charge_percent <= 20) {
    batt_color = EVENT_COLOR_ALERT;
  } else if (batt.charge_percent <= 40) {
    batt_color = EVENT_COLOR_WARN;
  }

  char batt_buf[8];
  snprintf(batt_buf, sizeof(batt_buf), "%d%%", batt.charge_percent);

  int16_t dot_x = bounds.size.w - H_PAD - 4;
  int16_t dot_y = (HEADER_HEIGHT - 16) / 2;
#if defined(PBL_ROUND)
  dot_y += 2;
#endif
  GColor dot_color = color_for_event(connected ? EVENT_COLOR_GOOD : EVENT_COLOR_ALERT);
  graphics_context_set_fill_color(ctx, dot_color);
  graphics_context_set_stroke_color(ctx, dot_color);
  if (connected) {
    graphics_fill_circle(ctx, GPoint(dot_x, dot_y), 3);
  } else {
    graphics_draw_circle(ctx, GPoint(dot_x, dot_y), 3);
  }

  int16_t meta_y = dot_y - 9;
  graphics_context_set_text_color(ctx, color_for_event(batt_color));
  graphics_draw_text(
    ctx,
    batt_buf,
    s_header_meta_font,
    GRect(bounds.size.w - H_PAD - 48, meta_y, 38, 18),
    GTextOverflowModeTrailingEllipsis,
    GTextAlignmentRight,
    NULL
  );

  // Subtle shell prompt line.
  int16_t prompt_y = bounds.size.h - 17;
  graphics_context_set_text_color(ctx, color_for_event(EVENT_COLOR_MUTED));
  graphics_draw_text(
    ctx,
    "$ tail -f",
    s_header_meta_font,
    GRect(H_PAD, prompt_y, bounds.size.w - (2 * H_PAD), 16),
    GTextOverflowModeTrailingEllipsis,
    GTextAlignmentLeft,
    NULL
  );
}

static void on_header_battery(BatteryChargeState charge) {
  s_header_batt = charge;
  if (s_visible && s_header_layer != NULL) {
    layer_mark_dirty(s_header_layer);
  }
}

static void on_header_connection(bool connected) {
  s_header_connected = connected;
  if (s_visible && s_header_layer != NULL) {
    layer_mark_dirty(s_header_layer);
  }
}

/************************** Marquee (one-shot on shake) **************/

// If `text` starts with a short log tag (1..4 chars) followed by space(s),
// return the byte offset where the payload begins; otherwise 0.
static size_t find_prefix_end(const char *text) {
  if (text == NULL) {
    return 0;
  }
  size_t i = 0;
  while (i < 4 && text[i] != '\0' && text[i] != ' ') {
    i++;
  }
  if (i == 0 || text[i] != ' ') {
    return 0;
  }
  while (text[i] == ' ') {
    i++;
  }
  return (text[i] != '\0') ? i : 0;
}

static void marquee_stop(void) {
  bool was_active = (s_marquee_age >= 0);
  if (s_marquee_timer != NULL) {
    app_timer_cancel(s_marquee_timer);
    s_marquee_timer = NULL;
  }
  s_marquee_age = -1;
  s_marquee_offset = 0;
  s_marquee_overflow = 0;
  s_marquee_body_offset = 0;
  s_marquee_prefix_w = 0;
  s_marquee_phase = MARQUEE_PAUSE_START;
  if (s_marquee_layer != NULL) {
    layer_set_hidden(s_marquee_layer, true);
  }
  if (was_active && s_events_layer != NULL) {
    layer_mark_dirty(s_events_layer);
  }
}

static void marquee_tick(void *context) {
  (void)context;
  s_marquee_timer = NULL;

  if (s_marquee_layer == NULL || s_marquee_age < 0 || s_marquee_overflow <= 0) {
    marquee_stop();
    return;
  }

  switch (s_marquee_phase) {
    case MARQUEE_PAUSE_START:
      s_marquee_phase = MARQUEE_SCROLL;
      s_marquee_timer = app_timer_register(MARQUEE_TICK_MS, marquee_tick, NULL);
      break;
    case MARQUEE_SCROLL:
      s_marquee_offset += marquee_step_px();
      if (s_marquee_offset >= s_marquee_overflow) {
        s_marquee_offset = s_marquee_overflow;
        s_marquee_phase = MARQUEE_PAUSE_END;
        s_marquee_timer = app_timer_register(MARQUEE_END_PAUSE_MS, marquee_tick, NULL);
      } else {
        s_marquee_timer = app_timer_register(MARQUEE_TICK_MS, marquee_tick, NULL);
      }
      layer_mark_dirty(s_marquee_layer);
      break;
    case MARQUEE_PAUSE_END:
      // One-shot complete: stop timer and return to static ellipsized row.
      marquee_stop();
      break;
  }
}

static bool marquee_start_at_age(const GRect *bounds, int16_t view_w, size_t age, int16_t y) {
  const EventEntry *entry = event_log_get_history(&s_log, age);
  if (entry == NULL) {
    return false;
  }
  GFont font = font_for_entry(entry);
  GSize measured = graphics_text_layout_get_content_size(
    entry->text,
    font,
    GRect(0, 0, 2000, s_line_box_height),
    GTextOverflowModeFill,
    GTextAlignmentLeft
  );
  if (measured.w <= view_w) {
    return false;
  }

  size_t body_off = find_prefix_end(entry->text);
  int16_t prefix_w = 0;
  int16_t scroll_text_w = measured.w;

  if (body_off > 0 && body_off < 12) {
    char prefix[12];
    memcpy(prefix, entry->text, body_off);
    prefix[body_off] = '\0';
    GSize p_size = graphics_text_layout_get_content_size(
      prefix,
      font,
      GRect(0, 0, view_w, s_line_box_height),
      GTextOverflowModeFill,
      GTextAlignmentLeft
    );
    GSize b_size = graphics_text_layout_get_content_size(
      entry->text + body_off,
      font,
      GRect(0, 0, 2000, s_line_box_height),
      GTextOverflowModeFill,
      GTextAlignmentLeft
    );
    if (p_size.w > 0 && p_size.w < view_w - 20 && b_size.w > (view_w - p_size.w)) {
      prefix_w = p_size.w;
      scroll_text_w = b_size.w;
    } else {
      body_off = 0;
    }
  } else {
    body_off = 0;
  }

  int16_t scroll_view_w = view_w - prefix_w;
  s_marquee_age = (int)age;
  s_marquee_body_offset = body_off;
  s_marquee_prefix_w = prefix_w;
  s_marquee_text_w = scroll_text_w;
  s_marquee_overflow = scroll_text_w - scroll_view_w + 6;
  s_marquee_offset = 0;
  s_marquee_phase = MARQUEE_PAUSE_START;
  layer_set_frame(s_marquee_layer,
                  GRect(bounds->origin.x + H_PAD + prefix_w, y, scroll_view_w, s_line_box_height));
  layer_set_hidden(s_marquee_layer, false);
  layer_mark_dirty(s_events_layer);
  layer_mark_dirty(s_marquee_layer);
  s_marquee_timer = app_timer_register(MARQUEE_START_PAUSE_MS, marquee_tick, NULL);
  return true;
}

static void marquee_trigger_from(size_t start_age, bool wrap, int exclude_age) {
  if (!s_visible || s_anim != NULL || s_events_layer == NULL || s_marquee_layer == NULL) {
    return;
  }

#if PBL_API_EXISTS(layer_get_unobstructed_bounds)
  GRect bounds = layer_get_unobstructed_bounds(s_events_layer);
#else
  GRect bounds = layer_get_bounds(s_events_layer);
#endif
  int16_t view_w = bounds.size.w - (2 * H_PAD);
  if (view_w <= 0) {
    return;
  }

  int16_t base_y = bounds.origin.y + TOP_PAD;
  size_t count = event_log_history_count(&s_log);
  uint32_t seen_bucket_mask = 0;
  int wrapped_age = -1;
  int16_t wrapped_y = 0;

  // Find the next visible active (latest-of-its-type) line that overflows.
  for (size_t age = 0; age < count; age++) {
    int16_t y = base_y + (int16_t)(age * s_line_height);
    if (y >= bounds.origin.y + bounds.size.h) {
      break;
    }
    const EventEntry *entry = event_log_get_history(&s_log, age);
    if (entry == NULL) {
      continue;
    }

    uint32_t bit = 1u << entry_bucket(entry);
    if (seen_bucket_mask & bit) {
      continue;
    }
    seen_bucket_mask |= bit;

    if ((int)age == exclude_age) {
      continue;
    }
    if (age < start_age) {
      if (wrap && wrapped_age < 0) {
        GSize measured = graphics_text_layout_get_content_size(
          entry->text,
          font_for_entry(entry),
          GRect(0, 0, 2000, s_line_box_height),
          GTextOverflowModeFill,
          GTextAlignmentLeft
        );
        if (measured.w > view_w) {
          wrapped_age = (int)age;
          wrapped_y = y;
        }
      }
      continue;
    }
    if (marquee_start_at_age(&bounds, view_w, age, y)) {
      return;
    }
  }

  if (wrap && wrapped_age >= 0) {
    marquee_start_at_age(&bounds, view_w, (size_t)wrapped_age, wrapped_y);
  }
}

static void marquee_auto_start(void *context) {
  (void)context;
  s_marquee_timer = NULL;
  if (!s_visible || s_marquee_age >= 0) {
    return;
  }
  marquee_trigger_from(0, false, -1);
}

static void tap_handler(AccelAxisType axis, int32_t direction) {
  (void)axis;
  (void)direction;
  if (s_marquee_age >= 0) {
    int prev_age = s_marquee_age;
    marquee_stop();
    marquee_trigger_from((size_t)prev_age + 1, true, prev_age);
    return;
  }
  marquee_trigger_from(0, false, -1);
}

static void marquee_layer_update(Layer *layer, GContext *ctx) {
  if (s_marquee_age < 0) {
    return;
  }
  const EventEntry *entry = event_log_get_history(&s_log, (size_t)s_marquee_age);
  if (entry == NULL) {
    return;
  }
  GRect bounds = layer_get_bounds(layer);
  const char *text = entry->text + s_marquee_body_offset;
  graphics_context_set_text_color(ctx, color_for_event((EventColor)entry->color));
  graphics_draw_text(
    ctx,
    text,
    font_for_entry(entry),
    GRect(-s_marquee_offset, 0, s_marquee_text_w + 8, bounds.size.h),
    GTextOverflowModeFill,
    GTextAlignmentLeft,
    NULL
  );
}

/************************** Rendering ********************************/

static void events_layer_update(Layer *layer, GContext *ctx) {
  GRect full_bounds = layer_get_bounds(layer);
#if PBL_API_EXISTS(layer_get_unobstructed_bounds)
  GRect bounds = layer_get_unobstructed_bounds(layer);
#else
  GRect bounds = full_bounds;
#endif

  graphics_context_set_fill_color(ctx, bg_color());
  graphics_fill_rect(ctx, full_bounds, 0, GCornerNone);

  size_t count = event_log_history_count(&s_log);
  int16_t text_width = bounds.size.w - (2 * H_PAD);
  if (count == 0 || text_width <= 0) {
    return;
  }

  int16_t base_y = bounds.origin.y + TOP_PAD + s_scroll_offset;
  uint32_t seen_bucket_mask = 0;

  for (size_t age = 0; age < count; age++) {
    const EventEntry *entry = event_log_get_history(&s_log, age);
    if (entry == NULL) {
      continue;
    }

    // Track the newest occurrence of each event type independently.
    // External (PKJS) plugins split by color so music/phone/calendar don't collide.
    uint32_t bit = 1u << entry_bucket(entry);
    bool is_superseded = (seen_bucket_mask & bit) != 0;
    seen_bucket_mask |= bit;

    if (s_marquee_age >= 0 && age == (size_t)s_marquee_age) {
      if (s_marquee_body_offset > 0 && s_marquee_body_offset < 12) {
        int16_t py = base_y + (int16_t)(age * s_line_height);
        if (py < bounds.origin.y + bounds.size.h && py + s_line_box_height >= bounds.origin.y) {
          char prefix[12];
          memcpy(prefix, entry->text, s_marquee_body_offset);
          prefix[s_marquee_body_offset] = '\0';
          graphics_context_set_text_color(ctx, color_for_event((EventColor)entry->color));
          graphics_draw_text(
            ctx,
            prefix,
            font_for_entry(entry),
            GRect(bounds.origin.x + H_PAD, py, s_marquee_prefix_w + 2, s_line_box_height),
            GTextOverflowModeFill,
            GTextAlignmentLeft,
            NULL
          );
        }
      }
      continue;
    }

    int16_t y = base_y + (int16_t)(age * s_line_height);
    if (y >= bounds.origin.y + bounds.size.h) {
      break;
    }
    if (y + s_line_box_height < bounds.origin.y) {
      continue;
    }

    EventColor effective_color = is_superseded ? EVENT_COLOR_MUTED : (EventColor)entry->color;
    graphics_context_set_text_color(ctx, color_for_event(effective_color));
    graphics_draw_text(
      ctx,
      entry->text,
      font_for_entry(entry),
      GRect(bounds.origin.x + H_PAD, y, text_width, s_line_box_height),
      GTextOverflowModeTrailingEllipsis,
      GTextAlignmentLeft,
      NULL
    );
  }

  // Static block cursor after the last visible entry (zero timer / battery cost).
  int16_t cursor_y = base_y + (int16_t)(count * s_line_height) + 2;
  if (cursor_y + s_line_height <= bounds.origin.y + bounds.size.h) {
    graphics_context_set_fill_color(ctx, color_for_event(EVENT_COLOR_GOOD));
    graphics_fill_rect(ctx, GRect(bounds.origin.x + H_PAD, cursor_y, 6, s_line_height - 4), 0, GCornerNone);
  }
}

#if PBL_API_EXISTS(unobstructed_area_service_subscribe)
static void unobstructed_change(AnimationProgress progress, void *context) {
  (void)progress;
  (void)context;
  marquee_stop();
  if (s_events_layer != NULL) {
    layer_mark_dirty(s_events_layer);
  }
}
#endif

/************************** Animation & Queue ************************/

static void start_next_animation(void);

static void marquee_sync_position(void) {
  if (s_marquee_age < 0 || s_events_layer == NULL || s_marquee_layer == NULL) {
    return;
  }
#if PBL_API_EXISTS(layer_get_unobstructed_bounds)
  GRect bounds = layer_get_unobstructed_bounds(s_events_layer);
#else
  GRect bounds = layer_get_bounds(s_events_layer);
#endif
  int16_t view_w = bounds.size.w - (2 * H_PAD);
  int16_t scroll_view_w = view_w - s_marquee_prefix_w;
  int16_t base_y = bounds.origin.y + TOP_PAD + s_scroll_offset;
  int16_t y = base_y + (int16_t)(s_marquee_age * s_line_height);
  if (y + s_line_box_height < bounds.origin.y || y >= bounds.origin.y + bounds.size.h || scroll_view_w <= 0) {
    marquee_stop();
    return;
  }
  layer_set_frame(s_marquee_layer,
                  GRect(bounds.origin.x + H_PAD + s_marquee_prefix_w, y, scroll_view_w, s_line_box_height));
}

static void marquee_on_entry_pushed(const EventEntry *pushed) {
  if (s_marquee_age < 0) {
    return;
  }
  int next_age = s_marquee_age + 1;
  if (next_age >= EVENT_HISTORY_CAPACITY) {
    marquee_stop();
    return;
  }
  const EventEntry *cur = event_log_get_history(&s_log, (size_t)next_age);
  if (cur == NULL || entry_bucket(pushed) == entry_bucket(cur)) {
    marquee_stop();
    return;
  }
  s_marquee_age = next_age;
}

static void anim_update(Animation *animation, const AnimationProgress progress) {
  (void)animation;
  int32_t remaining = ANIMATION_NORMALIZED_MAX - (int32_t)progress;
  s_scroll_offset = (int16_t)(-(remaining * s_line_height) / ANIMATION_NORMALIZED_MAX);
  marquee_sync_position();
  layer_mark_dirty(s_events_layer);
}

static void anim_stopped(Animation *animation, bool finished, void *context) {
  (void)animation;
  (void)context;
  s_anim = NULL;
  s_scroll_offset = 0;
  marquee_sync_position();
  layer_mark_dirty(s_events_layer);

  if (finished && event_log_has_pending(&s_log)) {
    start_next_animation();
  }
}

static void start_next_animation(void) {
  if (s_anim != NULL) {
    return;
  }
  if (!s_config.slide_animation) {
    bool added = false;
    EventEntry pushed;
    while (event_log_pop_to_history(&s_log, &pushed)) {
      added = true;
      mark_latest_history_chunk_dirty();
      marquee_on_entry_pushed(&pushed);
    }
    if (added) {
      s_scroll_offset = 0;
      marquee_sync_position();
      layer_mark_dirty(s_events_layer);
    }
    return;
  }
  EventEntry pushed;
  if (!event_log_pop_to_history(&s_log, &pushed)) {
    return;
  }
  mark_latest_history_chunk_dirty();
  marquee_on_entry_pushed(&pushed);

  s_scroll_offset = -s_line_height;
  marquee_sync_position();
  layer_mark_dirty(s_events_layer);

  s_anim_impl.update = anim_update;
  s_anim = animation_create();
  animation_set_duration(s_anim, ANIMATION_DURATION_MS);
  animation_set_curve(s_anim, AnimationCurveEaseOut);
  animation_set_implementation(s_anim, &s_anim_impl);
  animation_set_handlers(s_anim, (AnimationHandlers){
    .stopped = anim_stopped,
  }, NULL);
  animation_schedule(s_anim);
}

static bool sync_auto_theme(void) {
  if (s_config.theme_mode != THEME_AUTO) {
    return false;
  }
  bool was_dark = s_is_dark;
  refresh_theme();
  if (s_is_dark != was_dark && s_window != NULL) {
    window_set_background_color(s_window, bg_color());
    if (s_events_layer != NULL) {
      layer_mark_dirty(s_events_layer);
    }
    if (s_header_layer != NULL) {
      layer_mark_dirty(s_header_layer);
    }
    return true;
  }
  return false;
}

static void on_plugin_tick(struct tm *tick_time, TimeUnits units_changed) {
  (void)tick_time;
  (void)units_changed;
  sync_auto_theme();
  if (s_visible && s_header_layer != NULL) {
    layer_mark_dirty(s_header_layer);
  }
}

static void on_plugin_event(EventSource source, EventColor color, const char *text) {
  if (!s_visible || text == NULL) {
    return;
  }
  bool match_color = (source == EVENT_SOURCE_EXTERNAL);
  const EventEntry *prev = event_log_last_from_source(&s_log, source, color, match_color);
  if (prev != NULL && strncmp(prev->text, text, EVENT_MAX_LEN - 1) == 0) {
    return;
  }
  event_log_enqueue(&s_log, source, color, text);
  if (s_events_layer != NULL) {
    start_next_animation();
  }
}

/************************** AppMessage *******************************/

static bool read_int_tuple(DictionaryIterator *iter, uint32_t key, int32_t *out) {
  Tuple *t = dict_find(iter, key);
  if (t == NULL) {
    return false;
  }
  if (t->type == TUPLE_INT) {
    switch (t->length) {
      case 1:
        *out = t->value->int8;
        return true;
      case 2:
        *out = t->value->int16;
        return true;
      case 4:
        *out = t->value->int32;
        return true;
      default:
        return false;
    }
  }
  if (t->type == TUPLE_UINT) {
    switch (t->length) {
      case 1:
        *out = (int32_t)t->value->uint8;
        return true;
      case 2:
        *out = (int32_t)t->value->uint16;
        return true;
      case 4:
        *out = (int32_t)t->value->uint32;
        return true;
      default:
        return false;
    }
  }
  return false;
}

static bool read_bool_tuple(DictionaryIterator *iter, uint32_t key, bool *target) {
  int32_t val = 0;
  if (!read_int_tuple(iter, key, &val)) {
    return false;
  }
  *target = (val != 0);
  return true;
}

static bool read_u8_tuple(DictionaryIterator *iter, uint32_t key, uint8_t *target) {
  int32_t val = 0;
  if (!read_int_tuple(iter, key, &val)) {
    return false;
  }
  *target = (uint8_t)val;
  return true;
}

static void apply_config_message(DictionaryIterator *iter) {
  bool changed = false;
  changed |= read_bool_tuple(iter, MESSAGE_KEY_CFG_VIBRATE_BT, &s_config.vibrate_on_bt);
  changed |= read_bool_tuple(iter, MESSAGE_KEY_CFG_AUTO_MARQUEE, &s_config.auto_marquee);
  changed |= read_bool_tuple(iter, MESSAGE_KEY_CFG_SLIDE_ANIM, &s_config.slide_animation);
  changed |= read_bool_tuple(iter, MESSAGE_KEY_CFG_ENABLE_TIME, &s_config.enable_time);
  changed |= read_bool_tuple(iter, MESSAGE_KEY_CFG_ENABLE_QUIET, &s_config.enable_quiet_time);
  changed |= read_bool_tuple(iter, MESSAGE_KEY_CFG_ENABLE_BT, &s_config.enable_bluetooth);
  changed |= read_bool_tuple(iter, MESSAGE_KEY_CFG_ENABLE_BATT, &s_config.enable_battery);
  changed |= read_bool_tuple(iter, MESSAGE_KEY_CFG_ENABLE_FOCUS, &s_config.enable_focus);
  changed |= read_bool_tuple(iter, MESSAGE_KEY_CFG_ENABLE_HEALTH, &s_config.enable_health);
  changed |= read_u8_tuple(iter, MESSAGE_KEY_CFG_THEME_MODE, &s_config.theme_mode);
  changed |= read_u8_tuple(iter, MESSAGE_KEY_CFG_DARK_START, &s_config.dark_start_hour);
  changed |= read_u8_tuple(iter, MESSAGE_KEY_CFG_LIGHT_START, &s_config.light_start_hour);
  changed |= read_u8_tuple(iter, MESSAGE_KEY_CFG_FONT_SIZE, &s_config.font_size);
  changed |= read_u8_tuple(iter, MESSAGE_KEY_CFG_TIME_MODE, &s_config.time_mode);
  changed |= read_u8_tuple(iter, MESSAGE_KEY_CFG_TIME_INTERVAL, &s_config.time_interval);

  if (changed) {
    app_config_sanitize(&s_config);
    config_save();
    marquee_stop();
    refresh_theme();
    apply_font_size();
    plugins_apply_config(&s_config);
    window_set_background_color(s_window, bg_color());
    if (s_events_layer != NULL) {
      layer_mark_dirty(s_events_layer);
    }
    if (s_header_layer != NULL) {
      layer_mark_dirty(s_header_layer);
    }
  }
}

static void inbox_received_callback(DictionaryIterator *iter, void *context) {
  (void)context;
  apply_config_message(iter);
  if (s_visible) {
    plugins_handle_message(iter);
  }
}

static void inbox_dropped_callback(AppMessageResult reason, void *context) {
  (void)context;
  APP_LOG(APP_LOG_LEVEL_WARNING, "AppMessage inbox dropped: %d", (int)reason);
}

static void outbox_failed_callback(DictionaryIterator *failed, AppMessageResult reason, void *context) {
  (void)failed;
  (void)context;
  APP_LOG(APP_LOG_LEVEL_WARNING, "AppMessage outbox failed: %d", (int)reason);
}

/************************** Visibility / Focus ***********************/

static void set_tap_subscribed(bool subscribed) {
  if (subscribed && !s_tap_subscribed) {
    accel_tap_service_subscribe(tap_handler);
    s_tap_subscribed = true;
  } else if (!subscribed && s_tap_subscribed) {
    accel_tap_service_unsubscribe();
    s_tap_subscribed = false;
  }
}

static void set_visible(bool visible) {
  if (s_visible == visible) {
    return;
  }
  s_visible = visible;
  if (!visible) {
    marquee_stop();
    if (s_anim != NULL) {
      animation_unschedule(s_anim);
      s_anim = NULL;
      s_scroll_offset = 0;
    }
    set_tap_subscribed(false);
    plugins_set_visible(false);
    if (s_dirty_chunk_mask != 0) {
      history_save();
    }
  } else {
    plugins_set_visible(true);
    set_tap_subscribed(true);
    if (!sync_auto_theme() && s_header_layer != NULL) {
      layer_mark_dirty(s_header_layer);
    }
    plugins_notify_focus(true);
  }
}

static void will_focus_handler(bool in_focus) {
  if (!in_focus) {
    set_visible(false);
  }
}

static void did_focus_handler(bool in_focus) {
  set_visible(in_focus);
}

/************************** Window Lifecycle *************************/

static void window_load(Window *window) {
  Layer *root_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root_layer);

  config_load();
  refresh_theme();
  window_set_background_color(window, bg_color());

#if defined(PBL_PLATFORM_EMERY)
  s_header_font = fonts_get_system_font(FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM);
#else
  s_header_font = fonts_get_system_font(FONT_KEY_LECO_20_BOLD_NUMBERS);
#endif
  s_header_meta_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  apply_font_size();

  GRect header_bounds = GRect(0, 0, bounds.size.w, HEADER_HEIGHT);
  s_header_layer = layer_create(header_bounds);
  layer_set_update_proc(s_header_layer, header_layer_update);
  layer_add_child(root_layer, s_header_layer);

  GRect events_bounds = GRect(0, HEADER_HEIGHT, bounds.size.w, bounds.size.h - HEADER_HEIGHT);
  s_events_layer = layer_create(events_bounds);
  layer_set_update_proc(s_events_layer, events_layer_update);
  layer_add_child(root_layer, s_events_layer);

  s_marquee_layer = layer_create(GRect(H_PAD, events_bounds.size.h - BOTTOM_PAD - s_line_box_height,
                                       events_bounds.size.w - (2 * H_PAD), s_line_box_height));
  layer_set_update_proc(s_marquee_layer, marquee_layer_update);
  layer_set_hidden(s_marquee_layer, true);
  layer_add_child(s_events_layer, s_marquee_layer);

#if PBL_API_EXISTS(unobstructed_area_service_subscribe)
  unobstructed_area_service_subscribe((UnobstructedAreaHandlers){
    .change = unobstructed_change,
  }, NULL);
#endif

  s_visible = true;
  set_tap_subscribed(true);

  event_log_init(&s_log);
  history_load();
  s_dirty_chunk_mask = 0;
  layer_mark_dirty(s_events_layer);

  app_message_register_inbox_received(inbox_received_callback);
  app_message_register_inbox_dropped(inbox_dropped_callback);
  app_message_register_outbox_failed(outbox_failed_callback);
  app_message_open(APPMESSAGE_INBOX_SIZE, APPMESSAGE_OUTBOX_SIZE);

  plugins_set_tick_hook(on_plugin_tick);
  plugins_set_status_hooks(on_header_battery, on_header_connection);
  plugins_set_always_tick(true);
  plugins_init(on_plugin_event, &s_config);

  app_focus_service_subscribe_handlers((AppFocusHandlers){
    .will_focus = will_focus_handler,
    .did_focus = did_focus_handler,
  });

  // Optionally scroll the newest overflowing line once shortly after opening.
  if (s_config.auto_marquee) {
    s_marquee_timer = app_timer_register(500, marquee_auto_start, NULL);
  }
}

static void window_unload(Window *window) {
  (void)window;
  app_focus_service_unsubscribe();
  s_visible = false;
  plugins_deinit();
  set_tap_subscribed(false);
  app_message_deregister_callbacks();

#if PBL_API_EXISTS(unobstructed_area_service_unsubscribe)
  unobstructed_area_service_unsubscribe();
#endif

  marquee_stop();

  if (s_anim != NULL) {
    animation_unschedule(s_anim);
    s_anim = NULL;
  }

  if (s_dirty_chunk_mask != 0) {
    history_save();
  }

  layer_destroy(s_marquee_layer);
  s_marquee_layer = NULL;

  layer_destroy(s_events_layer);
  s_events_layer = NULL;

  layer_destroy(s_header_layer);
  s_header_layer = NULL;

  if (s_custom_font_small != NULL) {
    fonts_unload_custom_font(s_custom_font_small);
    s_custom_font_small = NULL;
  }
  if (s_custom_font != NULL) {
    fonts_unload_custom_font(s_custom_font);
    s_custom_font = NULL;
  }
  s_font = NULL;
}

/************************** App Lifecycle ****************************/

static void init(void) {
  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);
}

static void deinit(void) {
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
