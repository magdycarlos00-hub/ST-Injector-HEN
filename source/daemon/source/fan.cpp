/*
Copyright (C) 2025 etaHEN / LightningMods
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

/* The /dev/icc_fan interface comes from drakmor's fan_target (PS5) and
 * Scene-Collective/ps4-fan-threshold (PS4). */

#include "config.h"
#include "daemon.h"
#include "globals.h"
#include "log.h"
#include "system_includes.h"

#include <sys/ioctl.h>
#include <time.h>

#ifdef __ORBIS__
#define FAN_OPEN_FLAGS O_RDONLY
#endif

#ifdef __PROSPERO__
#define FAN_OPEN_FLAGS 0x10002
#endif

#define FAN_GET_AUTOSERVO 0xC01C8F08UL
#define FAN_SET_AUTOSERVO 0xC01C8F07UL
#define FAN_CONFIG_SIZE 28
#define FAN_TARGET_BYTE 5
#define FAN_POLL_SECONDS 2

static bool valid_target(unsigned value) {
  return value >= FAN_TARGET_MIN && value <= FAN_TARGET_MAX;
}

static bool write_target(int fd, const uint8_t *current, unsigned target) {
  uint8_t request[FAN_CONFIG_SIZE], verified[FAN_CONFIG_SIZE]{};

  memcpy(request, current, sizeof(request));
  request[FAN_TARGET_BYTE] = (uint8_t)target;

  return !ioctl(fd, FAN_SET_AUTOSERVO, request) &&
         !ioctl(fd, FAN_GET_AUTOSERVO, verified) &&
         verified[FAN_TARGET_BYTE] == target;
}

static bool control(int requested, unsigned &target, unsigned &stock,
                    std::string &error) {
  config_map settings = read_config();

  int fd = open("/dev/icc_fan", FAN_OPEN_FLAGS);

  if (fd < 0) {
    error = "Cannot open fan controller: " + std::string(strerror(errno));
    return false;
  }

  uint8_t current[FAN_CONFIG_SIZE]{};

  if (ioctl(fd, FAN_GET_AUTOSERVO, current) ||
      !valid_target(current[FAN_TARGET_BYTE])) {
    error = "Cannot read a valid fan temperature target";
    close(fd);
    return false;
  }

  stock = FAN_TARGET_STOCK;

  if ((unsigned)config_number(settings, "fan.stock", 0) != stock &&
      !set_config_int("fan.stock", stock)) {
    error = "Cannot save the original fan target";
    close(fd);
    return false;
  }

  unsigned saved = (unsigned)config_number(settings, "fan.target", 0);

  target = requested >= 0        ? (unsigned)requested
           : valid_target(saved) ? saved
                                 : current[FAN_TARGET_BYTE];

  bool changed = current[FAN_TARGET_BYTE] != target;

  if (changed && !write_target(fd, current, target)) {
    error = "Fan target write/readback failed";

    if (!write_target(fd, current, current[FAN_TARGET_BYTE]))
      error += "; previous target could not be restored";

    close(fd);

    return false;
  }

  if (saved != target && !set_config_int("fan.target", target)) {
    error = "Cannot save fan target to config.ini";

    if (changed && !write_target(fd, current, current[FAN_TARGET_BYTE]))
      error += "; previous target could not be restored";

    close(fd);

    return false;
  }

  close(fd);

  return true;
}

static bool read_fan_setting(bool original, unsigned &value,
                             std::string &error) {
  unsigned target, stock;

  if (!control(-1, target, stock, error))
    return false;

  value = original ? stock : target;

  return true;
}

bool read_fan_settings(unsigned &target, unsigned &stock, std::string &error) {
  return control(-1, target, stock, error);
}

bool set_fan_target(unsigned requested, std::string &error) {
  if (!valid_target(requested)) {
    error = "Fan target must be 50-95 C";
    return false;
  }

  unsigned target, stock;

  return control((int)requested, target, stock, error);
}

void update_fan_control() {
  static time_t next;
  static std::string reported;

  timespec now{};

  clock_gettime(CLOCK_MONOTONIC, &now);

  if (now.tv_sec < next)
    return;

  next = now.tv_sec + FAN_POLL_SECONDS;

  unsigned target;
  std::string error;

  if (!read_fan_setting(false, target, error) && error != reported)
    hen_log(INFO, "[Fan] %s", error.c_str());

  reported = error;
}
