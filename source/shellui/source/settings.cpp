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

#include "config.h"
#include "ipc.h"
#include "log.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

#include "core.h"
#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "helpers.h"
#include "nav_patch.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "utilities.h"

static unsigned setting_requests[SHELLUI_SETTING_COUNT],
    setting_completed[SHELLUI_SETTING_COUNT];
static unsigned integer_requests[SHELLUI_INTEGER_COUNT],
    integer_completed[SHELLUI_INTEGER_COUNT];

void queue_integer_setting(unsigned index, unsigned value) {
  if (index >= SHELLUI_INTEGER_COUNT ||
      value < shellui_integer_settings[index].minimum ||
      value > shellui_integer_settings[index].maximum)
    return;

  unsigned previous =
      __atomic_load_n(&integer_requests[index], __ATOMIC_ACQUIRE);
  unsigned next = ((previous & ~255u) + 256u) | value;

  __atomic_store_n(&integer_requests[index], next, __ATOMIC_RELEASE);
}

unsigned shellui_integer_value(unsigned index) {
  if (index >= SHELLUI_INTEGER_COUNT)
    return 0;

  unsigned request =
      __atomic_load_n(&integer_requests[index], __ATOMIC_ACQUIRE);

  if (request != __atomic_load_n(&integer_completed[index], __ATOMIC_ACQUIRE))
    return request & 255u;

  unsigned value =
      __atomic_load_n(index == SHELLUI_FAN_INDEX ? &api->fan_target
                                                 : &api->overlay_colors[index],
                      __ATOMIC_ACQUIRE);

  return value >= shellui_integer_settings[index].minimum &&
                 value <= shellui_integer_settings[index].maximum
             ? value
             : shellui_integer_default(index);
}

static unsigned number_wanted[SHELLUI_NUMBER_COUNT],
    number_requested[SHELLUI_NUMBER_COUNT],
    number_completed[SHELLUI_NUMBER_COUNT];

void queue_number(unsigned index, unsigned value) {
  if (index >= SHELLUI_NUMBER_COUNT || value > shellui_numbers[index].maximum)
    return;

  __atomic_store_n(&number_wanted[index], value, __ATOMIC_RELEASE);
  __atomic_add_fetch(&number_requested[index], 1, __ATOMIC_RELEASE);
}

unsigned shellui_number_value(unsigned index) {
  if (index >= SHELLUI_NUMBER_COUNT)
    return 0;

  if (__atomic_load_n(&number_requested[index], __ATOMIC_ACQUIRE) !=
      __atomic_load_n(&number_completed[index], __ATOMIC_ACQUIRE))
    return __atomic_load_n(&number_wanted[index], __ATOMIC_ACQUIRE);

  unsigned value = __atomic_load_n(&api->numbers[index], __ATOMIC_ACQUIRE);

  return value <= shellui_numbers[index].maximum
             ? value
             : (unsigned)config_default_number(shellui_numbers[index].key);
}

void queue_setting(uint64_t bit, bool enabled) {
  for (unsigned i = 0; i < SHELLUI_SETTING_COUNT; ++i) {
    if (shellui_settings[i].bit != bit)
      continue;

    unsigned previous = __atomic_load_n(&setting_requests[i], __ATOMIC_ACQUIRE);
    unsigned next = ((previous & ~1u) + 2u) | (enabled ? 1u : 0u);

    __atomic_store_n(&setting_requests[i], next, __ATOMIC_RELEASE);
  }
}

uint64_t shellui_options() {
  uint64_t options = __atomic_load_n(&api->ui_options, __ATOMIC_ACQUIRE);

  for (unsigned i = 0; i < SHELLUI_SETTING_COUNT; ++i) {
    unsigned request = __atomic_load_n(&setting_requests[i], __ATOMIC_ACQUIRE);

    if (request != __atomic_load_n(&setting_completed[i], __ATOMIC_ACQUIRE))
      options = (options & ~shellui_settings[i].bit) |
                ((request & 1) ? shellui_settings[i].bit : 0);
  }

  return options;
}

void save_settings() {
  for (unsigned i = 0; i < SHELLUI_SETTING_COUNT; ++i) {
    unsigned request = __atomic_load_n(&setting_requests[i], __ATOMIC_ACQUIRE);

    if (request == __atomic_load_n(&setting_completed[i], __ATOMIC_ACQUIRE))
      continue;

    unsigned char packet[128] = {0, 0, 0, SET_SETTING, ARG_STRING, 0, 0, 0, 0};
    size_t length = 0;

    while (shellui_settings[i].key[length])
      ++length;

    packet[8] = length;

    for (size_t j = 0; j < length; ++j)
      packet[9 + j] = shellui_settings[i].key[j];

    packet[9 + length] = ARG_BOOL;
    packet[10 + length] = request & 1;

    uint32_t status = ~0u;
    char saved = 0;
    int fd = connection(LOCAL_PORT, IPC_SERVER_TIMEOUT);
    bool ok = fd >= 0 && transfer_setting(fd, packet, 11 + length, true) &&
              transfer_setting(fd, &status, sizeof(status), false) && !status &&
              transfer_setting(fd, &saved, 1, false) &&
              saved == ((request & 1) ? '1' : '0');

    if (fd >= 0)
      api->close_fn(fd);

    if (ok) {
      if (request & 1)
        __atomic_fetch_or(&api->ui_options, shellui_settings[i].bit,
                          __ATOMIC_RELEASE);
      else
        __atomic_fetch_and(&api->ui_options, ~shellui_settings[i].bit,
                           __ATOMIC_RELEASE);
    } else {
      hen_log(ERROR, "[Settings] Save failed; returning to daemon settings");
    }

    __atomic_store_n(&setting_completed[i], request, __ATOMIC_RELEASE);
  }

  for (unsigned i = 0; i < SHELLUI_INTEGER_COUNT; ++i) {
    unsigned request = __atomic_load_n(&integer_requests[i], __ATOMIC_ACQUIRE);

    if (request == __atomic_load_n(&integer_completed[i], __ATOMIC_ACQUIRE))
      continue;

    const char *key = shellui_integer_settings[i].key;
    unsigned char packet[128] = {0, 0, 0, SET_SETTING, ARG_STRING, 0, 0, 0, 0};
    size_t length = strlen(key);

    packet[8] = length;
    memcpy(packet + 9, key, length);
    packet[9 + length] = ARG_INT;

    uint32_t value = htonl(request & 255u);

    memcpy(packet + 10 + length, &value, sizeof(value));

    uint32_t status = ~0u;
    char expected[4], saved[4]{};
    int digits = snprintf(expected, sizeof(expected), "%u", request & 255u);
    int fd = connection(LOCAL_PORT, IPC_SERVER_TIMEOUT);
    bool ok = fd >= 0 && transfer_setting(fd, packet, 14 + length, true) &&
              transfer_setting(fd, &status, sizeof(status), false) && !status &&
              transfer_setting(fd, saved, digits, false) &&
              !strcmp(saved, expected);

    if (fd >= 0)
      api->close_fn(fd);

    if (ok) {
      __atomic_store_n(i == SHELLUI_FAN_INDEX ? &api->fan_target
                                              : &api->overlay_colors[i],
                       request & 255u, __ATOMIC_RELEASE);
    } else
      hen_log(ERROR,
              "[Settings] Integer save failed; returning to daemon settings");

    __atomic_store_n(&integer_completed[i], request, __ATOMIC_RELEASE);
  }

  for (unsigned i = 0; i < SHELLUI_NUMBER_COUNT; ++i) {
    unsigned order_request =
        __atomic_load_n(&number_requested[i], __ATOMIC_ACQUIRE);

    if (order_request ==
        __atomic_load_n(&number_completed[i], __ATOMIC_ACQUIRE))
      continue;

    const char *key = shellui_numbers[i].key;
    unsigned code = __atomic_load_n(&number_wanted[i], __ATOMIC_ACQUIRE);
    unsigned char packet[128] = {0, 0, 0, SET_SETTING, ARG_STRING, 0, 0, 0, 0};
    size_t length = strlen(key);

    packet[8] = length;
    memcpy(packet + 9, key, length);
    packet[9 + length] = ARG_INT;

    uint32_t value = htonl(code);

    memcpy(packet + 10 + length, &value, sizeof(value));

    uint32_t status = ~0u;
    char expected[12], saved[12]{};
    int digits = snprintf(expected, sizeof(expected), "%u", code);
    int fd = connection(LOCAL_PORT, IPC_SERVER_TIMEOUT);
    bool ok = fd >= 0 && transfer_setting(fd, packet, 14 + length, true) &&
              transfer_setting(fd, &status, sizeof(status), false) && !status &&
              transfer_setting(fd, saved, digits, false) &&
              !strcmp(saved, expected);

    if (fd >= 0)
      api->close_fn(fd);

    if (ok)
      __atomic_store_n(&api->numbers[i], code, __ATOMIC_RELEASE);

    if (!ok)
      hen_log(FAIL, "[Settings] %s=%u could not be saved", key, code);

    __atomic_store_n(&number_completed[i], order_request, __ATOMIC_RELEASE);
  }
}

#endif
