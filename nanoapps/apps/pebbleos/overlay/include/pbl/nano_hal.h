/* SPDX-FileCopyrightText: 2026 nano7kit contributors */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Callbacks the NanoApps shim registers before starting the kernel. */

struct pbl_nano_ops {
  uint64_t (*monotonic_us)(void);
  int64_t (*unix_time)(void);
  /* Flash: missing regions read as 0xFF. Return 0 on success. */
  int (*flash_read)(uint32_t addr, void *buf, uint32_t len);
  int (*flash_write)(uint32_t addr, const void *buf, uint32_t len);
  int (*flash_erase)(uint32_t addr, uint32_t len);
};

void pbl_nano_set_ops(const struct pbl_nano_ops *ops);
const struct pbl_nano_ops *pbl_nano_ops(void);

/* Heap must be set before pbl_nano_kernel_start(). */
void pbl_nano_memory_init(void *base, size_t size);

int pbl_nano_kernel_start(void);
void pbl_nano_kernel_run(void);
/* True once the kernel asked for a reboot; the host stops running it. */
bool pbl_nano_wants_reboot(void);
void pbl_nano_timer_poll(void);
void pbl_nano_button(int key, int down);
const uint16_t *pbl_nano_fb_rgb565(void);
bool pbl_nano_display_painted(void);

enum {
  PBL_NANO_KEY_BACK = 0,
  PBL_NANO_KEY_UP = 1,
  PBL_NANO_KEY_SELECT = 2,
  PBL_NANO_KEY_DOWN = 3
};

/* Third-party apps (Samsa). The app's scratch and arena must be set
 * before pbl_nano_kernel_start(); without them apps do not run. */
void pbl_nano_samsa_buffers(void *scratch, size_t scratch_size, void *arena, size_t arena_size);
/* Offer a .pbw held by the host; 1 taken, 0 busy or no Samsa. The buffer
 * stays the host's until pbl_nano_pbw_poll() reports the install done. */
int pbl_nano_pbw_offer(const void *pbw, size_t len);
/* 1 once the install offered last is done: result 0 failed, 1 installed,
 * 2 already there; the app's name and its PROCESS_INFO flags. */
int pbl_nano_pbw_poll(int *result, char *name, size_t name_size, uint32_t *flags);
/* 1 when this build runs third-party apps. */
int pbl_nano_has_samsa(void);

/* The iPod's sensors and player, read by the host once per frame. */
struct pbl_nano_sensor_frame {
  uint32_t now_ms;
  bool has_battery;
  bool charging;
  int battery_pct;
  bool has_accel;
  int16_t accel[3]; /* milli-g, Pebble axes */
  int media_state;  /* 0 playing, 1 paused, 2 stopped, -1 no player */
};
void pbl_nano_sensors(const struct pbl_nano_sensor_frame *frame);
/* Seconds the watch's clock is set away from the iPod's (Set Time). */
int64_t pbl_nano_rtc_offset(void);
void pbl_nano_rtc_set_offset(int64_t offset_s);

/* A MusicCommand the Music app sent, or -1. */
int pbl_nano_media_take_command(void);

#define PBL_NANO_FLASH_SIZE 0x400000u
#define PBL_NANO_HEAP_SIZE  (384u * 1024u)
