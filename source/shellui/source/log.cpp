/*
Copyright (C) 2026 ItsJokerZz

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.
*/

#ifdef __ORBIS__

#include "log.h"
#include "system_includes.h"

#include "shellui_hooks.h"

static void ring_log(const char *s) {
  size_t n = 0;

  while (s[n])
    ++n;

  if (__atomic_exchange_n(&api->log_lock, 1, __ATOMIC_ACQUIRE))
    return;

  uint32_t end = api->log_write;
  uint32_t start = __atomic_load_n(&api->log_read, __ATOMIC_ACQUIRE);

  if (n <= SHELLUI_LOG_SIZE && end - start <= SHELLUI_LOG_SIZE - n) {
    char *buffer = (char *)api + SHELLUI_LOG_OFFSET;

    for (size_t i = 0; i < n; ++i)
      buffer[(end + i) % SHELLUI_LOG_SIZE] = s[i];

    __atomic_store_n(&api->log_write, end + n, __ATOMIC_RELEASE);
  }

  __atomic_store_n(&api->log_lock, 0, __ATOMIC_RELEASE);
}

void hen_log(log_level level, const char *format, ...) {
  char line[512];
  size_t prefix = 0;
  va_list args;

  va_start(args, format);
  hen_log_format(level, format, args, line, sizeof(line), &prefix);
  va_end(args);

  ring_log(line);
}

#endif
