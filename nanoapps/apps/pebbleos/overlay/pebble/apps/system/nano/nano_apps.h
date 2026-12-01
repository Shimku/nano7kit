/* SPDX-FileCopyrightText: 2026 nano7kit contributors */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <process_management/pebble_process_md.h>

/* Built-in apps of the nano 7G build. */
const PebbleProcessMd *nano_stopwatch_get_app_info(void);
const PebbleProcessMd *nano_timer_get_app_info(void);
