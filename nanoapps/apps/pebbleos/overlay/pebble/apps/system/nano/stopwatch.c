/* SPDX-FileCopyrightText: 2026 nano7kit contributors */
/* SPDX-License-Identifier: Apache-2.0 */

/* Stopwatch for the nano 7G build. Select starts and stops, Down marks a
 * lap while running and resets when stopped. It keeps running when you
 * leave it: the start is kept as wall-clock time, so the elapsed time is
 * right when it is opened again. */

#include "nano_apps.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <pbl/i18n/i18n.h>

#include <applib/app.h>
#include <applib/app_malloc.h>
#include <applib/app_timer.h>
#include <applib/fonts/fonts.h>
#include <applib/persist.h>
#include <applib/ui/ui.h>
#include <process_state/app_state/app_state.h>
#include <resource/resource_ids.auto.h>
#include <syscall/syscall.h>

#define MAX_LAPS    20
#define KEY_STATE   1
#define FRAME_MS    50

typedef struct {
  uint32_t version;
  bool running;
  int64_t acc_ms;      /* elapsed before the current run */
  int64_t start_wall;  /* wall-clock seconds the current run began */
  uint16_t start_ms;
  uint8_t laps;
  int64_t lap_ms[MAX_LAPS];
} SwState;

typedef struct {
  Window *window;
  TextLayer *time_layer;
  TextLayer *lap_layer;
  TextLayer *hint_layer;
  ActionBarLayer *bar;
  GBitmap *icon_start;
  GBitmap *icon_pause;
  GBitmap *icon_lap;
  GBitmap *icon_reset;
  AppTimer *timer;
  SwState st;
  char time_buf[16];
  char lap_buf[96];
} SwData;

static int64_t prv_wall_ms(void) {
  time_t s;
  uint16_t ms;
  sys_get_time_ms(&s, &ms);
  return (int64_t)s * 1000 + ms;
}

static int64_t prv_elapsed(const SwState *st) {
  int64_t e = st->acc_ms;
  if (st->running) {
    int64_t run = prv_wall_ms() - (st->start_wall * 1000 + st->start_ms);
    if (run > 0) {
      e += run;
    }
  }
  return e;
}

static void prv_format(char *buf, size_t n, int64_t ms, bool hundredths) {
  if (ms < 0) {
    ms = 0;
  }
  const unsigned h = (unsigned)(ms / 3600000);
  const unsigned m = (unsigned)((ms / 60000) % 60);
  const unsigned s = (unsigned)((ms / 1000) % 60);
  const unsigned cs = (unsigned)((ms / 10) % 100);
  if (h > 0) {
    snprintf(buf, n, "%u:%02u:%02u", h, m, s);
  } else if (hundredths) {
    snprintf(buf, n, "%02u:%02u.%02u", m, s, cs);
  } else {
    snprintf(buf, n, "%02u:%02u", m, s);
  }
}

static void prv_save(SwData *d) {
  persist_write_data(KEY_STATE, &d->st, sizeof(d->st));
}

static void prv_update_laps(SwData *d) {
  d->lap_buf[0] = '\0';
  size_t at = 0;
  const int first = d->st.laps > 3 ? d->st.laps - 3 : 0;
  for (int i = d->st.laps - 1; i >= first; i--) {
    char t[16];
    const int64_t prev = i > 0 ? d->st.lap_ms[i - 1] : 0;
    prv_format(t, sizeof(t), d->st.lap_ms[i] - prev, true);
    at += snprintf(d->lap_buf + at, sizeof(d->lap_buf) - at, "Lap %d  %s\n", i + 1, t);
    if (at >= sizeof(d->lap_buf)) {
      break;
    }
  }
  text_layer_set_text(d->lap_layer, d->lap_buf);
}

static void prv_update_bar(SwData *d) {
  action_bar_layer_set_icon(d->bar, BUTTON_ID_SELECT,
                            d->st.running ? d->icon_pause : d->icon_start);
  action_bar_layer_set_icon(d->bar, BUTTON_ID_DOWN, d->st.running ? d->icon_lap : d->icon_reset);
  text_layer_set_text(d->hint_layer, d->st.running ? pbl_i18n_get("Down: lap", d)
                                                   : pbl_i18n_get("Down: reset", d));
}

static void prv_tick(void *data) {
  SwData *d = data;
  prv_format(d->time_buf, sizeof(d->time_buf), prv_elapsed(&d->st), true);
  text_layer_set_text(d->time_layer, d->time_buf);
  d->timer = d->st.running ? app_timer_register(FRAME_MS, prv_tick, d) : nullptr;
}

static void prv_select(ClickRecognizerRef rec, void *ctx) {
  SwData *d = ctx;
  if (d->st.running) {
    d->st.acc_ms = prv_elapsed(&d->st);
    d->st.running = false;
  } else {
    time_t s;
    uint16_t ms;
    sys_get_time_ms(&s, &ms);
    d->st.start_wall = s;
    d->st.start_ms = ms;
    d->st.running = true;
  }
  prv_save(d);
  prv_update_bar(d);
  if (d->timer) {
    app_timer_cancel(d->timer);
    d->timer = nullptr;
  }
  prv_tick(d);
}

static void prv_down(ClickRecognizerRef rec, void *ctx) {
  SwData *d = ctx;
  if (d->st.running) {
    if (d->st.laps == MAX_LAPS) {
      memmove(&d->st.lap_ms[0], &d->st.lap_ms[1], sizeof(d->st.lap_ms[0]) * (MAX_LAPS - 1));
      d->st.laps--;
    }
    d->st.lap_ms[d->st.laps++] = prv_elapsed(&d->st);
  } else {
    d->st.acc_ms = 0;
    d->st.laps = 0;
  }
  prv_save(d);
  prv_update_laps(d);
  prv_update_bar(d);
  prv_tick(d);
}

static void prv_click_config(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_down);
}

static void prv_window_load(Window *window) {
  SwData *d = window_get_user_data(window);
  Layer *root = window_get_root_layer(window);
  const GRect b = layer_get_bounds_by_value(root);
  const int16_t w = b.size.w - ACTION_BAR_WIDTH;

  d->time_layer = text_layer_create(GRect(0, 40, w, 50));
  text_layer_set_font(d->time_layer, fonts_get_system_font(FONT_KEY_LECO_32_BOLD_NUMBERS));
  text_layer_set_text_alignment(d->time_layer, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(d->time_layer));

  d->lap_layer = text_layer_create(GRect(4, 100, w - 8, 80));
  text_layer_set_font(d->lap_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(d->lap_layer, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(d->lap_layer));

  d->hint_layer = text_layer_create(GRect(0, b.size.h - 26, w, 22));
  text_layer_set_font(d->hint_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14));
  text_layer_set_text_alignment(d->hint_layer, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(d->hint_layer));

  TextLayer *title = text_layer_create(GRect(0, 6, w, 24));
  text_layer_set_font(title, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(title, GTextAlignmentCenter);
  text_layer_set_text(title, pbl_i18n_get("Stopwatch", d));
  layer_add_child(root, text_layer_get_layer(title));

  d->icon_start = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_START);
  d->icon_pause = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_PAUSE);
  d->icon_lap = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_CHECK);
  d->icon_reset = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_X);
  d->bar = action_bar_layer_create();
  action_bar_layer_set_context(d->bar, d);
  action_bar_layer_set_click_config_provider(d->bar, prv_click_config);
  action_bar_layer_add_to_window(d->bar, window);

  prv_update_laps(d);
  prv_update_bar(d);
  prv_tick(d);
}

static void prv_init(void) {
  SwData *d = app_zalloc_check(sizeof(SwData));
  app_state_set_user_data(d);
  if (persist_read_data(KEY_STATE, &d->st, sizeof(d->st)) != (int)sizeof(d->st) ||
      d->st.version != 1 || d->st.laps > MAX_LAPS) {
    memset(&d->st, 0, sizeof(d->st));
    d->st.version = 1;
  }
  d->window = window_create();
  window_set_user_data(d->window, d);
  window_set_window_handlers(d->window, &(WindowHandlers){.load = prv_window_load});
  app_window_stack_push(d->window, true);
}

static void prv_main(void) {
  prv_init();
  app_event_loop();
  SwData *d = app_state_get_user_data();
  prv_save(d);
  pbl_i18n_free_all(d);
}

const PebbleProcessMd *nano_stopwatch_get_app_info(void) {
  static const PebbleProcessMdSystem s_info = {
    .common =
        {
          .main_func = prv_main,
          /* 6e616e6f-0001-4d0e-9a51-7374707761c1 */
          .uuid = {0x6e, 0x61, 0x6e, 0x6f, 0x00, 0x01, 0x4d, 0x0e, 0x9a, 0x51, 0x73, 0x74,
                   0x70, 0x77, 0x61, 0xc1},
        },
    .name = pbl_i18n_noop("Stopwatch"),
    .icon_resource_id = RESOURCE_ID_DURATION_TINY,
  };
  return &s_info.common;
}
