/* SPDX-FileCopyrightText: 2026 nano7kit contributors */
/* SPDX-License-Identifier: MIT */

/* NanoApps side of the hosted PebbleOS kernel: time, file-backed flash
 * under /Apps/Data/PebbleOS, and the pebbleos_host_* hooks.
 */

#include "hb_sdk.h"
#include "hb_heap.h"
#include "pebbleos_host.h"
#include <pbl/nano_hal.h>

#include <string.h>

#define DATA_DIR   "/Apps/Data/PebbleOS"
#define FLASH_DIR  "/Apps/Data/PebbleOS/flash"
#define PBPACK_PATH "/Apps/Data/PebbleOS/system_resources.pbpack"
#define BANK_SIZE  0x10000u
#define BANK_COUNT (PBL_NANO_FLASH_SIZE / BANK_SIZE)

/* Flash banks are cached in RAM and written back once per frame (or
 * when a slot is reused), not on every kernel write. A bank that is all
 * 0xFF is the erased state, so its file is removed instead of written.
 * Slot 0 lives in .bss; up to three more come from the app's aux block
 * when there is room. */
#define MAX_SLOTS  4
#define AUX_SLOTS  3

/* Third-party apps (.pbw) run in the Samsa interpreter, which needs a
 * scratch area and an arena for the app's view of firmware objects. They
 * share the aux block with the kernel heap and the flash slots, sized to
 * the room there is: first the largest that fits with all flash slots. */
#define APPS_DIR    "/Apps/Data/PebbleOS/apps"
#define APPS_LOG    "/Apps/Data/PebbleOS/apps-log.txt"
#define CLOCK_FILE  "/Apps/Data/PebbleOS/clock-offset.txt"
#define MAX_PBWS    48
#define PBW_MAX     (1024u * 1024u)
#define NAME_MAX_   64

struct aux_plan {
    uint32_t samsa_kib; /* each of scratch and arena */
    int slots;
};

static const struct aux_plan s_plans[] = {
    {256, 3}, {192, 3}, {128, 3}, {128, 2}, {128, 1}, {128, 0},
    {0, 3}, {0, 2}, {0, 1}, {0, 0},
};

struct bank_slot {
    uint8_t *buf;
    int id;
    int dirty;
    uint32_t used;
};

static void prv_clock_load(void);

static uint8_t s_bank0[BANK_SIZE];
static struct bank_slot s_slots[MAX_SLOTS];
static int s_nslots;
static uint32_t s_clock;
static int s_started;
static void *s_aux;
static uint32_t s_samsa_kib;

/* .pbw files in APPS_DIR, offered to the kernel one at a time. */
static char s_pbw_names[MAX_PBWS][NAME_MAX_];
static int s_pbw_count;
static int s_pbw_next;
static int s_pbw_busy;
static void *s_pbw_buf;
static char s_log[4096];
static uint32_t s_log_len;
static int s_log_dirty;

static uint64_t prv_monotonic_us(void)
{
    return (uint64_t)hb_time_uptime_us();
}

static int64_t prv_days(int y, int m, int d)
{
    static const uint16_t md[12] = {
        0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334
    };
    int64_t days = (int64_t)(y - 1970) * 365;
    int y0;
    days += (y - 1969) / 4 - (y - 1901) / 100 + (y - 1601) / 400;
    days += md[m - 1] + (d - 1);
    /* Leap day in the current year, if we are past February. */
    y0 = y;
    if (m > 2 && ((y0 % 4 == 0 && y0 % 100 != 0) || (y0 % 400 == 0)))
        days += 1;
    return days;
}

static int64_t prv_unix_time(void)
{
    hb_rtc_time_t t;
    memset(&t, 0, sizeof(t));
    hb_rtc_read(&t);
    if (t.year < 1970 || t.month < 1 || t.month > 12 || t.day_of_month < 1)
        return 0;
    return prv_days(t.year, t.month, t.day_of_month) * 86400
        + (int64_t)t.hours * 3600 + (int64_t)t.minutes * 60 + t.seconds;
}

static void prv_bank_path(char *out, unsigned id)
{
    /* /Apps/Data/PebbleOS/flash/00.bin */
    char *p = out;
    const char *s = FLASH_DIR "/";
    while (*s) *p++ = *s++;
    p[0] = (char)('0' + (id / 16) % 16);
    if (p[0] > '9') p[0] = (char)('a' + (p[0] - '0' - 10));
    p[1] = (char)('0' + (id % 16));
    if (p[1] > '9') p[1] = (char)('a' + (p[1] - '0' - 10));
    p[2] = '.'; p[3] = 'b'; p[4] = 'i'; p[5] = 'n'; p[6] = 0;
}

static int prv_all_erased(const uint8_t *buf)
{
    const uint32_t *w = (const uint32_t *)buf;
    uint32_t i;
    for (i = 0; i < BANK_SIZE / 4u; i++)
        if (w[i] != 0xFFFFFFFFu)
            return 0;
    return 1;
}

static void prv_slot_flush(struct bank_slot *sl)
{
    char path[64];
    if (!sl->dirty || sl->id < 0)
        return;
    prv_bank_path(path, (unsigned)sl->id);
    if (prv_all_erased(sl->buf)) {
        if (hb_fs_exists(path))
            hb_fs_remove(path);
    } else {
        hb_fs_mkdir(DATA_DIR);
        hb_fs_mkdir(FLASH_DIR);
        hb_fs_write(path, sl->buf, BANK_SIZE);
    }
    sl->dirty = 0;
}

static void prv_flush_all(void)
{
    int i;
    for (i = 0; i < s_nslots; i++)
        prv_slot_flush(&s_slots[i]);
}

/* The slot holding bank `id`. With `load` 0 the old contents are not read
 * (the caller is about to erase the whole bank). */
static struct bank_slot *prv_bank(unsigned id, int load)
{
    char path[64];
    struct bank_slot *sl = &s_slots[0];
    uint32_t got;
    int i;
    for (i = 0; i < s_nslots; i++) {
        if (s_slots[i].id == (int)id) {
            s_slots[i].used = ++s_clock;
            return &s_slots[i];
        }
        if (s_slots[i].used < sl->used)
            sl = &s_slots[i];
    }
    prv_slot_flush(sl);
    sl->id = (int)id;
    sl->used = ++s_clock;
    memset(sl->buf, 0xFF, BANK_SIZE);
    if (!load)
        return sl;
    prv_bank_path(path, id);
    if (!hb_fs_exists(path))
        return sl;
    got = hb_fs_read(path, sl->buf, BANK_SIZE);
    if (got < BANK_SIZE)
        memset(sl->buf + got, 0xFF, BANK_SIZE - got);
    return sl;
}

static int prv_flash_read(uint32_t addr, void *buf, uint32_t len)
{
    uint8_t *out = (uint8_t *)buf;
    while (len) {
        unsigned id = addr / BANK_SIZE;
        uint32_t off = addr % BANK_SIZE;
        uint32_t n = BANK_SIZE - off;
        if (n > len) n = len;
        memcpy(out, prv_bank(id, 1)->buf + off, n);
        addr += n;
        out += n;
        len -= n;
    }
    return 0;
}

static int prv_flash_write(uint32_t addr, const void *buf, uint32_t len)
{
    const uint8_t *in = (const uint8_t *)buf;
    while (len) {
        unsigned id = addr / BANK_SIZE;
        uint32_t off = addr % BANK_SIZE;
        uint32_t n = BANK_SIZE - off;
        uint32_t i;
        struct bank_slot *sl;
        if (n > len) n = len;
        sl = prv_bank(id, 1);
        /* NOR flash only clears bits. */
        for (i = 0; i < n; i++)
            sl->buf[off + i] &= in[i];
        sl->dirty = 1;
        addr += n;
        in += n;
        len -= n;
    }
    return 0;
}

static int prv_flash_erase(uint32_t addr, uint32_t len)
{
    while (len) {
        unsigned id = addr / BANK_SIZE;
        uint32_t off = addr % BANK_SIZE;
        uint32_t n = BANK_SIZE - off;
        struct bank_slot *sl;
        if (n > len) n = len;
        sl = prv_bank(id, !(off == 0 && n == BANK_SIZE));
        memset(sl->buf + off, 0xFF, n);
        sl->dirty = 1;
        addr += n;
        len -= n;
    }
    return 0;
}

static const struct pbl_nano_ops s_ops = {
    .monotonic_us = prv_monotonic_us,
    .unix_time = prv_unix_time,
    .flash_read = prv_flash_read,
    .flash_write = prv_flash_write,
    .flash_erase = prv_flash_erase,
};

int pebbleos_host_available(void)
{
    return 1;
}

static uint32_t prv_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* The system resources (fonts, icons, the boot logo) are the first flash
 * banks. Without them the kernel cannot draw anything, so check that the
 * pack is there and complete before starting it. PebbleOS checks the CRC
 * itself at boot. */
#define RES_MANIFEST 12u
#define RES_ENTRY    16u
#define RES_TABLE    (RES_MANIFEST + 768u * RES_ENTRY)

int pebbleos_host_resources_ok(void)
{
    char path[64];
    uint32_t n, off, len, end, banks, i;
    prv_bank_path(path, 0);
    if (!hb_fs_exists(path) || hb_fs_size(path) != BANK_SIZE)
        return 0;
    if (hb_fs_read(path, s_bank0, BANK_SIZE) != BANK_SIZE)
        return 0;
    n = prv_le32(s_bank0);
    if (n == 0 || n > 768)
        return 0;
    off = prv_le32(s_bank0 + RES_MANIFEST + (n - 1) * RES_ENTRY + 4);
    len = prv_le32(s_bank0 + RES_MANIFEST + (n - 1) * RES_ENTRY + 8);
    end = RES_TABLE + off + len;
    if (end < off || end > 0x200000u)
        return 0;
    banks = (end + BANK_SIZE - 1) / BANK_SIZE;
    for (i = 1; i < banks; i++) {
        prv_bank_path(path, i);
        if (!hb_fs_exists(path) || hb_fs_size(path) != BANK_SIZE)
            return 0;
    }
    return 1;
}

int pebbleos_host_stopped(void)
{
    return s_started && pbl_nano_wants_reboot();
}

static void prv_slots_init(uint8_t *extra, int count)
{
    int i;
    s_slots[0].buf = s_bank0;
    for (i = 0; i < count; i++)
        s_slots[1 + i].buf = extra + (uint32_t)i * BANK_SIZE;
    s_nslots = 1 + count;
    for (i = 0; i < s_nslots; i++) {
        s_slots[i].id = -1;
        s_slots[i].dirty = 0;
        s_slots[i].used = 0;
    }
}

static void prv_log(const char *a, const char *b, const char *c)
{
    const char *parts[3];
    int i;
    parts[0] = a; parts[1] = b; parts[2] = c;
    for (i = 0; i < 3; i++) {
        const char *s = parts[i];
        while (s && *s && s_log_len < sizeof(s_log) - 2)
            s_log[s_log_len++] = *s++;
    }
    s_log[s_log_len++] = '\n';
    s_log_dirty = 1;
}

static void prv_u32(char *out, uint32_t v)
{
    char tmp[12];
    int n = 0, i;
    do { tmp[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < 11);
    for (i = 0; i < n; i++)
        out[i] = tmp[n - 1 - i];
    out[n] = 0;
}

static int prv_is_pbw(const char *name)
{
    uint32_t n = (uint32_t)strlen(name);
    const char *e;
    if (n < 5 || n >= NAME_MAX_ || name[0] == '.')
        return 0;
    e = name + n - 4;
    return e[0] == '.' && (e[1] | 32) == 'p' && (e[2] | 32) == 'b' && (e[3] | 32) == 'w';
}

/* The .pbw files of APPS_DIR in name order, so installs go the same way
 * each time. */
static void prv_scan_pbws(void)
{
    hb_dir_t d;
    char name[160];
    bool is_dir;
    int i, j;
    s_pbw_count = 0;
    s_pbw_next = 0;
    if (!hb_fs_is_dir(APPS_DIR))
        return;
    if (!hb_fs_dir_open(&d, APPS_DIR, false))
        return;
    while (s_pbw_count < MAX_PBWS && hb_fs_dir_next(&d, name, sizeof name, &is_dir)) {
        const char *base = name, *s;
        if (is_dir)
            continue;
        for (s = name; *s; s++)
            if (*s == '/')
                base = s + 1;
        if (!prv_is_pbw(base))
            continue;
        strcpy(s_pbw_names[s_pbw_count++], base);
    }
    hb_fs_dir_close(&d);
    for (i = 1; i < s_pbw_count; i++)
        for (j = i; j > 0 && strcmp(s_pbw_names[j - 1], s_pbw_names[j]) > 0; j--) {
            char tmp[NAME_MAX_];
            strcpy(tmp, s_pbw_names[j]);
            strcpy(s_pbw_names[j], s_pbw_names[j - 1]);
            strcpy(s_pbw_names[j - 1], tmp);
        }
}

static void prv_pbw_free(void)
{
    if (s_pbw_buf) {
        hb_os_free(s_pbw_buf);
        s_pbw_buf = 0;
    }
}

/* One step of installing the folder's apps, once per frame. */
static void prv_pbw_step(void)
{
    char path[sizeof(APPS_DIR) + NAME_MAX_ + 2];
    char name[32];
    uint32_t size, flags;
    int result;
    if (s_pbw_busy) {
        if (!pbl_nano_pbw_poll(&result, name, sizeof name, &flags))
            return;
        s_pbw_busy = 0;
        prv_pbw_free();
        if (result == 1)
            prv_log("installed ", name[0] ? name : s_pbw_names[s_pbw_next - 1],
                    (flags & 1u) ? " (watchface)" : " (app)");
        else if (result == 2)
            prv_log("already there: ", name[0] ? name : s_pbw_names[s_pbw_next - 1], "");
        else
            prv_log("could not install ", s_pbw_names[s_pbw_next - 1],
                    ": not a Pebble app for this watch, or no room left");
    }
    if (s_pbw_next >= s_pbw_count) {
        if (s_log_dirty) {
            char n[12];
            prv_u32(n, s_samsa_kib);
            prv_log("app memory: ", n, " KiB scratch + arena each");
            hb_fs_write(APPS_LOG, s_log, s_log_len);
            s_log_dirty = 0;
        }
        return;
    }
    {
        const char *base = s_pbw_names[s_pbw_next++];
        char *p = path;
        const char *s = APPS_DIR "/";
        while (*s) *p++ = *s++;
        s = base;
        while (*s) *p++ = *s++;
        *p = 0;
        size = hb_fs_size(path);
        if (size < 64 || size > PBW_MAX) {
            prv_log("skipped ", base, ": too big, add it with the copy script (--add-app)");
            return;
        }
        s_pbw_buf = hb_os_alloc(size);
        if (!s_pbw_buf) {
            prv_log("skipped ", base, ": not enough free memory to read it (add it with the copy script --add-app, or close other apps)");
            return;
        }
        if (hb_fs_read(path, s_pbw_buf, size) != size || !pbl_nano_pbw_offer(s_pbw_buf, size)) {
            prv_pbw_free();
            prv_log("skipped ", base, ": could not read it");
            return;
        }
        s_pbw_busy = 1;
    }
}

int pebbleos_host_start(void)
{
    int plan;
    if (s_started)
        return 1;
    hb_fs_mkdir(DATA_DIR);
    hb_fs_mkdir(FLASH_DIR);
    /* One block for the kernel heap and the extra flash slots. It is the
     * app's aux block, so the launcher frees it when the app is closed
     * (there is no quit callback). */
    if (HB_APP_AUX_BLOCK) {
        hb_os_free(HB_APP_AUX_BLOCK);
        HB_APP_AUX_BLOCK = 0;
    }
    s_aux = 0;
    for (plan = 0; plan < (int)(sizeof s_plans / sizeof s_plans[0]); plan++) {
        uint32_t samsa = pbl_nano_has_samsa() ? s_plans[plan].samsa_kib * 1024u : 0u;
        if (!pbl_nano_has_samsa() && s_plans[plan].samsa_kib)
            continue;
        s_aux = hb_os_alloc(PBL_NANO_HEAP_SIZE + 2u * samsa
                            + (uint32_t)s_plans[plan].slots * BANK_SIZE);
        if (s_aux)
            break;
    }
    if (!s_aux)
        return 0;
    HB_APP_AUX_BLOCK = s_aux;
    {
        uint32_t samsa = pbl_nano_has_samsa() ? s_plans[plan].samsa_kib * 1024u : 0u;
        uint8_t *at = (uint8_t *)s_aux + PBL_NANO_HEAP_SIZE;
        s_samsa_kib = samsa / 1024u;
        pbl_nano_samsa_buffers(samsa ? at : 0, samsa, samsa ? at + samsa : 0, samsa);
        prv_slots_init(at + 2u * samsa, s_plans[plan].slots);
    }
    /* The kernel heap initialises this block itself. */
    pbl_nano_set_ops(&s_ops);
    prv_clock_load();
    pbl_nano_memory_init(s_aux, PBL_NANO_HEAP_SIZE);
    if (!pbl_nano_kernel_start()) {
        prv_flush_all();
        hb_os_free(s_aux);
        HB_APP_AUX_BLOCK = 0;
        s_aux = 0;
        return -1;
    }
    prv_flush_all();
    s_started = 1;
    s_log_len = 0;
    s_log_dirty = 0;
    s_pbw_busy = 0;
    s_pbw_buf = 0;
    if (s_samsa_kib)
        prv_scan_pbws();
    else
        s_pbw_count = s_pbw_next = 0;
    return 1;
}

const uint16_t *pebbleos_host_fb(void)
{
    return s_started ? pbl_nano_fb_rgb565() : 0;
}

void pebbleos_host_button(int pebble_key, int down)
{
    if (s_started)
        pbl_nano_button(pebble_key, down);
}

/* The iPod's battery, accelerometer and player, handed to the kernel each
 * frame (battery and player every 16th frame). Music app commands run on
 * the iPod's player here, on the NanoApps thread, not on a kernel fiber. */
static uint32_t s_sensor_frame;
static int s_media_state = -1;

static void prv_sensors_in(void)
{
    struct pbl_nano_sensor_frame f;
    memset(&f, 0, sizeof(f));
    f.now_ms = hb_time_uptime_ms();
    if ((s_sensor_frame++ & 15u) == 0) {
        uint32_t level = hb_battery_level_0_to_15();
        if (level <= 15u) {
            f.has_battery = true;
            f.battery_pct = (int)((level * 100u + 7u) / 15u);
            f.charging = hb_battery_is_charging();
        }
        s_media_state = hb_media_state();
    }
    f.media_state = s_media_state;
    int32_t a[3];
    hb_accel_read_milli_g(a);
    /* iPod: +Z out of the screen reads +1 g lying screen up. Pebble reads
     * -1 g there, so every axis flips sign. */
    for (int i = 0; i < 3; i++) {
        int32_t v = -a[i];
        if (v > 4000) v = 4000;
        if (v < -4000) v = -4000;
        f.accel[i] = (int16_t)v;
    }
    f.has_accel = true;
    pbl_nano_sensors(&f);
}

/* The watch clock's offset from the iPod's, as decimal seconds. */
static int64_t s_saved_offset;

static void prv_clock_load(void)
{
    char buf[24];
    uint32_t n, i = 0;
    int64_t v = 0;
    int neg = 0;
    s_saved_offset = 0;
    if (!hb_fs_exists(CLOCK_FILE))
        return;
    n = hb_fs_read(CLOCK_FILE, buf, sizeof buf - 1);
    if (n == 0 || n >= sizeof buf)
        return;
    buf[n] = 0;
    if (buf[0] == '-') { neg = 1; i = 1; }
    for (; i < n && buf[i] >= '0' && buf[i] <= '9'; i++)
        v = v * 10 + (buf[i] - '0');
    /* More than 100 years either way is junk. */
    if (v > 3155760000LL)
        return;
    s_saved_offset = neg ? -v : v;
    pbl_nano_rtc_set_offset(s_saved_offset);
}

static void prv_clock_save(void)
{
    char buf[24];
    int64_t v = pbl_nano_rtc_offset();
    int i = 0, j;
    char tmp[22];
    uint64_t u;
    if (v == s_saved_offset)
        return;
    s_saved_offset = v;
    if (v == 0) {
        if (hb_fs_exists(CLOCK_FILE))
            hb_fs_remove(CLOCK_FILE);
        return;
    }
    u = v < 0 ? (uint64_t)(-v) : (uint64_t)v;
    if (v < 0) buf[i++] = '-';
    j = 0;
    do { tmp[j++] = (char)('0' + (int)(u % 10u)); u /= 10u; } while (u && j < 21);
    while (j) buf[i++] = tmp[--j];
    buf[i++] = '\n';
    hb_fs_write(CLOCK_FILE, buf, (uint32_t)i);
}

/* MusicCommand values (pbl/services/music.h). */
enum { MC_PLAY, MC_PAUSE, MC_TOGGLE, MC_NEXT, MC_PREV };

static void prv_media_out(void)
{
    int c = pbl_nano_media_take_command();
    if (c < 0)
        return;
    switch (c) {
    case MC_PLAY: hb_media_set_paused(false); break;
    case MC_PAUSE: hb_media_set_paused(true); break;
    case MC_TOGGLE: hb_media_toggle(); break;
    case MC_NEXT: hb_media_next(); break;
    case MC_PREV: hb_media_prev(); break;
    default: return;
    }
    s_media_state = hb_media_state();
    s_sensor_frame = 1; /* next battery and player read in 15 frames */
}

void pebbleos_host_tick(void)
{
    if (!s_started)
        return;
    prv_sensors_in();
    pbl_nano_timer_poll();
    pbl_nano_kernel_run();
    prv_media_out();
    if ((s_sensor_frame & 63u) == 5u)
        prv_clock_save();
    prv_pbw_step();
    prv_flush_all();
}
