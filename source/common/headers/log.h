/*
Copyright (C) 2025 John Törnblom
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

#pragma once

#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __ORBIS__
#include <ps4/klog.h>
#endif

#ifdef __PROSPERO__
#include <ps5/klog.h>
#endif

#include "ptrace.h"

typedef enum log_level { DEBUG, INFO, PASS, WARN, FAIL, ERROR, CRIT } log_level;

static inline log_level hen_log_clamp(log_level level) {
  return level >= DEBUG && level <= CRIT ? level : INFO;
}

static inline size_t hen_log_format(log_level level, const char *format,
                                    va_list args, char *line, size_t capacity,
                                    size_t *prefix) {
  static const char *const tags[] = {"DEBUG", "INFO",  "PASS", "WARN",
                                     "FAIL",  "ERROR", "CRIT"};
  size_t length;
  size_t used;
  int body;

  level = hen_log_clamp(level);
  used = (size_t)snprintf(line, capacity, "[%s]", tags[level]);
  *prefix = used;
  line[used++] = ' ';

  body = vsnprintf(line + used, capacity - used, format, args);
  length = used + (body > 0 ? (size_t)body : 0);

  if (length >= capacity)
    length = capacity - 1;

  if (line[length - 1] != '\n') {
    if (length + 1 >= capacity)
      length = capacity - 2;

    line[length++] = '\n';
  }

  line[length] = 0;

  return length;
}

#ifdef __cplusplus
extern "C" {
#endif

void hen_log(log_level level, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

#ifdef __ORBIS__
void hen_log_init(const char *component);
#endif

void hen_log_hold(void);
void hen_log_release(void);

void clear_logs(void);

#ifdef __cplusplus
}

struct LogHold {
  LogHold() { hen_log_hold(); }
  ~LogHold() { hen_log_release(); }

  LogHold(const LogHold &) = delete;
  LogHold &operator=(const LogHold &) = delete;
};
#endif

#define LOG_PUTS(s) hen_log(INFO, "%s", (s))
#define LOG_PRINTF(...) hen_log(INFO, __VA_ARGS__)

#ifdef __ORBIS__

#define LOG_PERROR(s)                                                          \
  hen_log(ERROR, "%s:%d:%s: errno=%d (%s)", __FILE__, __LINE__, (s), errno,    \
          strerror(errno))
#define LOG_PT_PERROR(pid, s)                                                  \
  hen_log(ERROR, "%s:%d:%s: pid=%d errno=%d (%s)", __FILE__, __LINE__, (s),    \
          (int)(pid), errno, strerror(errno))

#endif

#ifdef __PROSPERO__

#define LOG_PERROR(s)                                                          \
  hen_log(ERROR, "%s:%d:%s: %s", __FILE__, __LINE__, s, strerror(errno))
#define LOG_PT_PERROR(pid, s)                                                  \
  hen_log(ERROR, "%s:%d:%s: %s", __FILE__, __LINE__, s, strerror(pt_errno(pid)))

#endif
