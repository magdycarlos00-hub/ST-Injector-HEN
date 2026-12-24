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

#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "shellui_hooks.h"
#include "utilities.h"

namespace {
struct RtcDateTime {
  uint16_t year, month, day, hour, minute, second;
  uint32_t microsecond;
};

struct RtcTick {
  uint64_t tick;
};

constexpr int64_t kUnixToRtcSeconds = 62135596800LL;
constexpr uint64_t kTicksPerSecond = 1000000ULL;
constexpr unsigned kPassFrames = 30;

#ifdef __ORBIS__
constexpr const char *kRtcImage = "/app0/psm/Application/platform.dll";
#endif

#ifdef __PROSPERO__
constexpr const char *kRtcImage = "Sce.Vsh.ShellUI.Legacy.dll";
#endif

RtcDateTime civil_time(int64_t seconds) {
  int64_t days = seconds / 86400;
  int64_t rest = seconds % 86400;

  if (rest < 0) {
    rest += 86400;
    days--;
  }

  days += 719468;

  int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  int64_t day_of_era = days - era * 146097;
  int64_t year_of_era = (day_of_era - day_of_era / 1460 + day_of_era / 36524 -
                         day_of_era / 146096) /
                        365;
  int64_t day_of_year =
      day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
  int64_t shifted_month = (5 * day_of_year + 2) / 153;
  int64_t month = shifted_month < 10 ? shifted_month + 3 : shifted_month - 9;
  int64_t year = year_of_era + era * 400 + (month <= 2);

  return {(uint16_t)year,
          (uint16_t)month,
          (uint16_t)(day_of_year - (153 * shifted_month + 2) / 5 + 1),
          (uint16_t)(rest / 3600),
          (uint16_t)(rest % 3600 / 60),
          (uint16_t)(rest % 60),
          0};
}

MonoClass *rtc_wrapper() {
  MonoImage *image = get_dll_image(kRtcImage);

  return image ? mono_class_from_name(image, "Sce.Vsh.ShellUI.Settings.Rtc",
                                      "RtcWrapper")
               : nullptr;
}

bool set_local_time(MonoClass *rtc, RtcDateTime time) {
  int ok = 0;
  int result = Call<int>(
      &ok, find_method(rtc, "RtcSetCurrentClockLocalTime", 1), nullptr, &time);

  if (!ok || result < 0)
    hen_log(FAIL,
            "[Clock] Set to %04u/%02u/%02u %02u:%02u:%02u local refused (0x%x)",
            time.year, time.month, time.day, time.hour, time.minute,
            time.second, result);

  return ok && result >= 0;
}

bool set_network_time(MonoClass *rtc, int64_t seconds) {
  RtcTick utc{(uint64_t)(seconds + kUnixToRtcSeconds) * kTicksPerSecond};
  RtcTick local{};
  int ok = 0;
  int result = Call<int>(&ok, find_method(rtc, "RtcConvertUtcToLocalTime", 2),
                         nullptr, &utc, &local);

  if (ok && result >= 0 && local.tick)
    return set_local_time(rtc,
                          civil_time((int64_t)(local.tick / kTicksPerSecond) -
                                     kUnixToRtcSeconds));

  hen_log(WARN, "[Clock] No time zone conversion (0x%x), setting the UTC tick",
          result);

  ok = 0;
  result =
      Call<int>(&ok, find_method(rtc, "RtcSetCurrentTick", 1), nullptr, &utc);

  if (!ok || result < 0)
    hen_log(FAIL, "[Clock] Set from UTC %lld refused (0x%x)",
            (long long)seconds, result);

  return ok && result >= 0;
}
}

void run_clock_pass() {
  static unsigned frames;

  if (frames++ % kPassFrames)
    return;

  char text[32]{};

#ifdef __ORBIS__
  int fd = api->open_fn(CLOCK_MARKER, O_RDONLY);

  if (fd < 0)
    return;

  ssize_t size = api->read_fn(fd, text, sizeof(text) - 1);

  api->close_fn(fd);
#endif
#ifdef __PROSPERO__
  int fd = open(CLOCK_MARKER, O_RDONLY);

  if (fd < 0)
    return;

  ssize_t size = read(fd, text, sizeof(text) - 1);

  close(fd);
#endif

  unlink(CLOCK_MARKER);

  if (size <= 0)
    return;

  MonoClass *rtc = rtc_wrapper();

  if (!rtc) {
    hen_log(WARN, "[Clock] This firmware has no clock wrapper");
    ui_notify("The date and time could not be set");
    return;
  }

  bool fake = !strncmp(text, "fake", 4);
  int64_t seconds = fake ? 0 : strtol(text, nullptr, 10);
  bool done = fake ? set_local_time(rtc, {2025, 1, 1, 0, 0, 0, 0})
                   : seconds > 0 && set_network_time(rtc, seconds);

  ui_notify(done ? "Date and time updated"
                 : "The date and time could not be set");
}
