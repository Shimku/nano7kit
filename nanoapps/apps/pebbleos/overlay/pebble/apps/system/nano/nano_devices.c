/* SPDX-FileCopyrightText: 2026 nano7kit contributors */
/* SPDX-License-Identifier: Apache-2.0 */

/* The iPod's battery, accelerometer and music player, as PebbleOS sees
 * them. The host reads them once per frame on the NanoApps thread and
 * hands them over with pbl_nano_sensors(); they reach the services on
 * KernelMain. Music commands go the other way: the host takes them with
 * pbl_nano_media_take_command() and runs them on the iPod's player. */

#include <stdint.h>
#include <string.h>

#include <pbl/drivers/charger/sim.h>
#include <pbl/drivers/imu/sim.h>
#include <pbl/nano_hal.h>
#include <pbl/services/battery/battery_curve.h>
#include <pbl/services/battery/battery_state.h>
#include <pbl/services/music.h>
#include <pbl/services/music_internal.h>
#include <pbl_arch_posix.h>
#include <pbl/services/imu/units.h>

#include <kernel/events.h>

static struct pbl_nano_sensor_frame s_in;
static struct pbl_nano_sensor_frame s_work;
static volatile bool s_pending;
static volatile int s_command = -1;

static int s_last_pct = -1;
static int s_last_charging = -1;
static int s_last_media = -2;
static bool s_music_connected;
static uint32_t s_last_shake_ms;
static uint32_t s_frames;

/* Music: the iPod's own player, through the host. */

static bool prv_cmd_supported(MusicCommand command) {
  switch (command) {
    case MusicCommandPlay:
    case MusicCommandPause:
    case MusicCommandTogglePlayPause:
    case MusicCommandNextTrack:
    case MusicCommandPreviousTrack:
      return true;
    default:
      return false;
  }
}

static void prv_cmd_send(MusicCommand command) {
  if (prv_cmd_supported(command)) {
    s_command = (int)command;
  }
}

static bool prv_needs_phone(void) {
  return false;
}

static MusicServerCapability prv_caps(void) {
  return MusicServerCapabilityPlaybackStateReporting;
}

static void prv_low_latency(uint32_t period_ms) {
  (void)period_ms;
}

static const MusicServerImplementation s_ipod_music = {
  .debug_name = "iPod",
  .is_command_supported = prv_cmd_supported,
  .command_send = prv_cmd_send,
  .needs_user_to_start_playback_on_phone = prv_needs_phone,
  .get_capability_bitset = prv_caps,
  .request_low_latency_for_period = prv_low_latency,
};

int pbl_nano_media_take_command(void) {
  const int c = s_command;
  s_command = -1;
  return c;
}

static void prv_apply_music(int state) {
  static const char title[] = "iPod";
  static const char none[] = "Nothing playing";
  static const char artist[] = "Music on this iPod";
  if (!s_music_connected) {
    s_music_connected = music_set_connected_server(&s_ipod_music, true);
    if (!s_music_connected) {
      return;
    }
    music_update_player_name(title, sizeof(title) - 1);
  }
  if (state < 0 || state == 2) {
    music_update_now_playing(none, sizeof(none) - 1, artist, sizeof(artist) - 1, "", 0);
  } else {
    music_update_now_playing(title, sizeof(title) - 1, artist, sizeof(artist) - 1, "", 0);
  }
  const MusicPlayerStateUpdate update = {
    .playback_state = (state == 0) ? MusicPlayStatePlaying : MusicPlayStatePaused,
    .playback_rate_percent = (state == 0) ? 100 : 0,
    .elapsed_time_ms = 0,
  };
  music_update_player_playback_state(&update);
}

/* Battery: the iPod's 0..15 level as a percentage, on the Pebble curve. */

static void prv_apply_battery(int pct, bool charging) {
  pbl_charger_sim_set((uint8_t)pct, (int32_t)battery_curve_lookup_voltage_by_percent(pct, charging),
                      charging);
  if (s_last_pct < 0) {
    battery_state_reset_filter();
  }
}

/* Accelerometer: the latest sample, and a shake when the iPod is jolted. */

static void prv_apply_accel(const struct pbl_nano_sensor_frame *f) {
  const struct pbl_accel_sim_sample s = {.x = f->accel[0], .y = f->accel[1], .z = f->accel[2]};
  pbl_accel_sim_flush(SIM_ACCEL);
  (void)pbl_accel_sim_feed(SIM_ACCEL, &s, 1);
  const int32_t mag2 = (int32_t)s.x * s.x + (int32_t)s.y * s.y + (int32_t)s.z * s.z;
  /* About 2 g in any direction, at most once a second. */
  if (mag2 > 2000 * 2000 && f->now_ms - s_last_shake_ms > 1000U) {
    s_last_shake_ms = f->now_ms;
    const struct pbl_accel_event e = {.type = PBL_ACCEL_EVENT_SHAKE, .axis = AXIS_Z, .direction = 1};
    pbl_accel_sim_report_event(SIM_ACCEL, &e);
  }
}

static void prv_apply(void *data) {
  (void)data;
  struct pbl_nano_sensor_frame f = s_work;
  s_pending = false;
  s_frames++;
  if (f.has_battery && (f.battery_pct != s_last_pct || (int)f.charging != s_last_charging)) {
    prv_apply_battery(f.battery_pct, f.charging);
    s_last_pct = f.battery_pct;
    s_last_charging = f.charging;
  }
  if (f.has_accel) {
    prv_apply_accel(&f);
  }
  if (f.media_state != s_last_media) {
    s_last_media = f.media_state;
    prv_apply_music(f.media_state);
  }
}

static void prv_isr(void *arg) {
  (void)arg;
  if (s_pending) {
    return;
  }
  s_work = s_in;
  s_pending = true;
  event_put_isr(&(PebbleEvent){
    .type = PEBBLE_CALLBACK_EVENT,
    .callback = {.callback = prv_apply, .data = nullptr},
  });
}

void pbl_nano_sensors(const struct pbl_nano_sensor_frame *frame) {
  s_in = *frame;
  pbl_posix_irq_run(prv_isr, nullptr);
}
