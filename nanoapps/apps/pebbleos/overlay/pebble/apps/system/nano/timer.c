/* SPDX-FileCopyrightText: 2026 nano7kit contributors */
/* SPDX-License-Identifier: Apache-2.0 */

/* Countdown timer for the nano 7G build. Up and Down set the minutes,
 * then Select moves to the seconds, and Select again starts. While it
 * runs, Select pauses and Down cancels. When it ends PebbleOS opens it
 * with "Time's up" through the wakeup service, also from another app or
 * the watchface, as long as PebbleOS is open on the iPod. */

#include "nano_apps.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <pbl/i18n/i18n.h>

#include <applib/app.h>
#include <applib/app_launch_reason.h>
#include <applib/app_light.h>
#include <applib/app_malloc.h>
#include <applib/app_timer.h>
#include <applib/app_wakeup.h>
#include <applib/fonts/fonts.h>
#include <applib/persist.h>
#include <applib/ui/ui.h>
#include <applib/ui/vibes.h>
#include <process_state/app_state/app_state.h>
#include <resource/resource_ids.auto.h>
#include <syscall/syscall.h>

#define KEY_STATE 1
#define MAX_SECONDS (99 * 60 + 59)

typedef enum { EDIT_MIN, EDIT_SEC, RUNNING, PAUSED, DONE } Mode;

typedef struct {
  uint32_t version;
  uint8_t mode;
  int32_t set_s;     /* the length that was set */
  int32_t left_s;    /* when paused */
  int64_t end_wall;  /* when running: wall-clock second it ends */
  int32_t wakeup_id;
} TmState;

typedef struct {
  Window *window;
  TextLayer *title;
  TextLayer *time_layer;
  TextLayer *hint_layer;
  ActionBarLayer *bar;
  GBitmap *icon_up;
  GBitmap *icon_down;
  GBitmap *icon_check;
  GBitmap *icon_start;
  GBitmap *icon_pause;
  GBitmap *icon_x;
  AppTimer *timer;
  TmState st;
  char time_buf[16];
} TmData;

static int64_t prv_now(void) {
  time_t s;
  uint16_t ms;
  sys_get_time_ms(&s, &ms);
  return (int64_t)s;
}

static int32_t prv_left(const TmData *d) {
  if (d->st.mode == RUNNING) {
    const int64_t left = d->st.end_wall - prv_now();
    return left > 0 ? (int32_t)left : 0;
  }
  if (d->st.mode == PAUSED) {
    return d->st.left_s;
  }
  if (d->st.mode == DONE) {
    return 0;
  }
  return d->st.set_s;
}

static void prv_save(TmData *d) {
  persist_write_data(KEY_STATE, &d->st, sizeof(d->st));
}

static void prv_cancel_wakeup(TmData *d) {
  if (d->st.wakeup_id > 0) {
    app_wakeup_cancel(d->st.wakeup_id);
  }
  d->st.wakeup_id = 0;
}

static void prv_redraw(TmData *d);

static void prv_tick(void *data) {
  TmData *d = data;
  d->timer = nullptr;
  if (d->st.mode == RUNNING && prv_left(d) == 0) {
    prv_cancel_wakeup(d);
    d->st.mode = DONE;
    prv_save(d);
    app_light_enable_interaction();
    vibes_long_pulse();
  }
  prv_redraw(d);
  if (d->st.mode == RUNNING) {
    d->timer = app_timer_register(250, prv_tick, d);
  }
}

static void prv_redraw(TmData *d) {
  const int32_t left = prv_left(d);
  snprintf(d->time_buf, sizeof(d->time_buf), "%02d:%02d", (int)(left / 60), (int)(left % 60));
  text_layer_set_text(d->time_layer, d->time_buf);
  const char *title = "Timer";
  const char *hint = "";
  GBitmap *up = nullptr, *sel = nullptr, *down = nullptr;
  switch ((Mode)d->st.mode) {
    case EDIT_MIN:
      hint = "Up/Down: minutes";
      up = d->icon_up; sel = d->icon_check; down = d->icon_down;
      break;
    case EDIT_SEC:
      hint = "Up/Down: seconds";
      up = d->icon_up; sel = d->icon_start; down = d->icon_down;
      break;
    case RUNNING:
      hint = "Select: pause  Down: cancel";
      sel = d->icon_pause; down = d->icon_x;
      break;
    case PAUSED:
      title = "Paused";
      hint = "Select: go on  Down: cancel";
      sel = d->icon_start; down = d->icon_x;
      break;
    case DONE:
      title = "Time's up!";
      hint = "Select: again  Down: new time";
      sel = d->icon_start; down = d->icon_x;
      break;
  }
  text_layer_set_text(d->title, pbl_i18n_get(title, d));
  text_layer_set_text(d->hint_layer, pbl_i18n_get(hint, d));
  action_bar_layer_set_icon(d->bar, BUTTON_ID_UP, up);
  action_bar_layer_set_icon(d->bar, BUTTON_ID_SELECT, sel);
  action_bar_layer_set_icon(d->bar, BUTTON_ID_DOWN, down);
}

static void prv_start(TmData *d, int32_t seconds) {
  if (seconds <= 0) {
    return;
  }
  d->st.mode = RUNNING;
  d->st.end_wall = prv_now() + seconds;
  prv_cancel_wakeup(d);
  const WakeupId id = app_wakeup_schedule((pbl_time32_t)d->st.end_wall, 1, true);
  d->st.wakeup_id = id > 0 ? id : 0;
  prv_save(d);
}

static void prv_adjust(TmData *d, int dir) {
  int32_t s = d->st.set_s;
  if (d->st.mode == EDIT_MIN) {
    s += dir * 60;
  } else if (d->st.mode == EDIT_SEC) {
    const int32_t sec = (s % 60 + dir + 60) % 60;
    s = s - s % 60 + sec;
  } else {
    return;
  }
  if (s < 0) {
    s = 0;
  }
  if (s > MAX_SECONDS) {
    s = MAX_SECONDS;
  }
  d->st.set_s = s;
  prv_save(d);
  prv_redraw(d);
}

static void prv_up(ClickRecognizerRef rec, void *ctx) {
  prv_adjust(ctx, 1);
}

static void prv_select(ClickRecognizerRef rec, void *ctx) {
  TmData *d = ctx;
  switch ((Mode)d->st.mode) {
    case EDIT_MIN:
      d->st.mode = EDIT_SEC;
      break;
    case EDIT_SEC:
      prv_start(d, d->st.set_s);
      break;
    case RUNNING:
      d->st.left_s = prv_left(d);
      d->st.mode = PAUSED;
      prv_cancel_wakeup(d);
      break;
    case PAUSED:
      prv_start(d, d->st.left_s);
      break;
    case DONE:
      prv_start(d, d->st.set_s);
      break;
  }
  prv_save(d);
  if (d->timer) {
    app_timer_cancel(d->timer);
    d->timer = nullptr;
  }
  prv_tick(d);
}

static void prv_down(ClickRecognizerRef rec, void *ctx) {
  TmData *d = ctx;
  if (d->st.mode == EDIT_MIN || d->st.mode == EDIT_SEC) {
    prv_adjust(d, -1);
    return;
  }
  prv_cancel_wakeup(d);
  d->st.mode = EDIT_MIN;
  prv_save(d);
  prv_redraw(d);
}

static void prv_click_config(void *ctx) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 150, prv_up);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 150, prv_down);
}

static void prv_window_load(Window *window) {
  TmData *d = window_get_user_data(window);
  Layer *root = window_get_root_layer(window);
  const GRect b = layer_get_bounds_by_value(root);
  const int16_t w = b.size.w - ACTION_BAR_WIDTH;

  d->title = text_layer_create(GRect(0, 20, w, 30));
  text_layer_set_font(d->title, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD));
  text_layer_set_text_alignment(d->title, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(d->title));

  d->time_layer = text_layer_create(GRect(0, 70, w, 50));
  text_layer_set_font(d->time_layer, fonts_get_system_font(FONT_KEY_LECO_42_NUMBERS));
  text_layer_set_text_alignment(d->time_layer, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(d->time_layer));

  d->hint_layer = text_layer_create(GRect(2, b.size.h - 44, w - 4, 40));
  text_layer_set_font(d->hint_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14));
  text_layer_set_text_alignment(d->hint_layer, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(d->hint_layer));

  d->icon_up = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_UP);
  d->icon_down = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_DOWN);
  d->icon_check = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_CHECK);
  d->icon_start = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_START);
  d->icon_pause = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_PAUSE);
  d->icon_x = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_X);
  d->bar = action_bar_layer_create();
  action_bar_layer_set_context(d->bar, d);
  action_bar_layer_set_click_config_provider(d->bar, prv_click_config);
  action_bar_layer_add_to_window(d->bar, window);
  prv_tick(d);
}

static void prv_main(void) {
  TmData *d = app_zalloc_check(sizeof(TmData));
  app_state_set_user_data(d);
  if (persist_read_data(KEY_STATE, &d->st, sizeof(d->st)) != (int)sizeof(d->st) ||
      d->st.version != 1 || d->st.mode > DONE || d->st.set_s < 0 ||
      d->st.set_s > MAX_SECONDS) {
    memset(&d->st, 0, sizeof(d->st));
    d->st.version = 1;
    d->st.set_s = 5 * 60;
  }
  if (app_launch_reason() == APP_LAUNCH_WAKEUP && d->st.mode == RUNNING) {
    d->st.end_wall = prv_now();
  }
  d->window = window_create();
  window_set_user_data(d->window, d);
  window_set_window_handlers(d->window, &(WindowHandlers){.load = prv_window_load});
  app_window_stack_push(d->window, true);
  app_event_loop();
  prv_save(d);
  pbl_i18n_free_all(d);
}

const PebbleProcessMd *nano_timer_get_app_info(void) {
  static const PebbleProcessMdSystem s_info = {
    .common =
        {
          .main_func = prv_main,
          /* 6e616e6f-0002-4d0e-9a51-74696d6572c2 */
          .uuid = {0x6e, 0x61, 0x6e, 0x6f, 0x00, 0x02, 0x4d, 0x0e, 0x9a, 0x51, 0x74, 0x69,
                   0x6d, 0x65, 0x72, 0xc2},
        },
    .name = pbl_i18n_noop("Timer"),
    .icon_resource_id = RESOURCE_ID_GENERIC_REMINDER_TINY,
  };
  return &s_info.common;
}
