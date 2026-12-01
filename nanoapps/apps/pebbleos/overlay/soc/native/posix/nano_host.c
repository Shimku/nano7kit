/* SPDX-FileCopyrightText: 2026 nano7kit contributors */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <string.h>

#include <pbl/kernel/init.h>
#include <pbl/nano_hal.h>
#include <pbl_arch_posix.h>
#include <posix_host.h>

static const struct pbl_nano_ops *s_ops;
static uint32_t s_retained[POSIX_HOST_RETAINED_WORDS];
static uint64_t s_fallback_us;
static uint64_t s_boost_us;
static bool s_reboot;

void pbl_nano_set_ops(const struct pbl_nano_ops *ops) {
  s_ops = ops;
}

const struct pbl_nano_ops *pbl_nano_ops(void) {
  return s_ops;
}

void posix_host_option_register(const struct posix_host_option *option) {
  (void)option;
}

void posix_host_hook_register(const struct posix_host_hook *hook) {
  (void)hook;
}

void posix_host_wake(void) {
}

void posix_host_quit(void) {
}

void posix_host_reboot(void) {
  s_reboot = true;
  /* Return to the host frame; the shim restarts the kernel. */
  pbl_posix_cpu_wait(0);
  for (;;) {
  }
}

uint32_t *posix_host_retained(void) {
  return s_retained;
}

void posix_host_boost_us(uint64_t us) {
  s_boost_us += us;
}

uint64_t posix_host_monotonic_us(void) {
  uint64_t now;
  if (s_ops != nullptr && s_ops->monotonic_us != nullptr) {
    now = s_ops->monotonic_us();
  } else {
    now = ++s_fallback_us;
  }
  return now + s_boost_us;
}

const char *posix_host_exe_dir(void) {
  return "";
}

extern int pbl_app_main(void);

int pbl_nano_kernel_start(void) {
  s_reboot = false;
  pbl_posix_start(pbl_app_main);
  pbl_posix_run();
  return s_reboot ? 0 : 1;
}

void pbl_nano_kernel_run(void) {
  if (s_reboot) {
    return;
  }
  pbl_posix_run();
}

bool pbl_nano_wants_reboot(void) {
  return s_reboot;
}

/* Third-party apps: the host hands over .pbw files one at a time. */
#ifdef CONFIG_SAMSA
extern bool samsa_pbw_install(const void *pbw, size_t len);
extern void samsa_nano_set_app_buffers(void *scratch, size_t scratch_size, void *arena,
                                       size_t arena_size);

enum { PBW_IDLE, PBW_BUSY, PBW_DONE };
static volatile int s_pbw_state;
static int s_pbw_result;
static char s_pbw_name[32];
static uint32_t s_pbw_flags;

void samsa_nano_pbw_done(int result, const char *name, uint32_t flags) {
  s_pbw_result = result;
  s_pbw_flags = flags;
  strncpy(s_pbw_name, name ? name : "", sizeof(s_pbw_name) - 1);
  s_pbw_name[sizeof(s_pbw_name) - 1] = '\0';
}

/* Between slices of an app's code: let timers, other threads and the
 * NanoApps frame run, as a tick would on a watch. arch_irq_unlock() yields
 * to the host every 20 ms and switches threads when one is due. */
extern unsigned int arch_irq_lock(void);
extern void arch_irq_unlock(unsigned int key);

void samsa_preempt_point(void) {
  arch_irq_unlock(arch_irq_lock());
}

void samsa_pbw_release(void *pbw) {
  (void)pbw;
  s_pbw_state = PBW_DONE;
}

void pbl_nano_samsa_buffers(void *scratch, size_t scratch_size, void *arena, size_t arena_size) {
  samsa_nano_set_app_buffers(scratch, scratch_size, arena, arena_size);
}

int pbl_nano_pbw_offer(const void *pbw, size_t len) {
  if (s_pbw_state != PBW_IDLE || s_reboot) {
    return 0;
  }
  s_pbw_result = 0;
  s_pbw_name[0] = '\0';
  s_pbw_flags = 0;
  s_pbw_state = PBW_BUSY;
  if (!samsa_pbw_install(pbw, len)) {
    s_pbw_state = PBW_IDLE;
    return 0;
  }
  return 1;
}

int pbl_nano_pbw_poll(int *result, char *name, size_t name_size, uint32_t *flags) {
  if (s_pbw_state != PBW_DONE) {
    return 0;
  }
  *result = s_pbw_result;
  if (name_size) {
    strncpy(name, s_pbw_name, name_size - 1);
    name[name_size - 1] = '\0';
  }
  *flags = s_pbw_flags;
  s_pbw_state = PBW_IDLE;
  return 1;
}

int pbl_nano_has_samsa(void) {
  return 1;
}
#else
void pbl_nano_samsa_buffers(void *scratch, size_t scratch_size, void *arena, size_t arena_size) {
  (void)scratch;
  (void)scratch_size;
  (void)arena;
  (void)arena_size;
}

int pbl_nano_pbw_offer(const void *pbw, size_t len) {
  (void)pbw;
  (void)len;
  return 0;
}

int pbl_nano_pbw_poll(int *result, char *name, size_t name_size, uint32_t *flags) {
  (void)result;
  (void)name;
  (void)name_size;
  (void)flags;
  return 0;
}

int pbl_nano_has_samsa(void) {
  return 0;
}
#endif
