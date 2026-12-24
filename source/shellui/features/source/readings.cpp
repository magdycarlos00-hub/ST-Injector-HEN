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

#include "globals.h"
#include "log.h"
#include "process.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"

#include "shellui_hooks.h"
#include "utilities.h"

#include "overlay_internal.h"
#include <time.h>

#ifdef __PROSPERO__
#include <sys/ioctl.h>
#include <sys/statvfs.h>
#endif

using namespace overlay_detail;

namespace overlay_detail {
bool fan_duty(unsigned &duty) {
  uint16_t raw = 0;
  uint64_t chassis = 0;

#ifdef __ORBIS__
  if (!sceKernelGetCurrentFanDuty)
    return false;
#endif

  if (sceKernelGetCurrentFanDuty(&raw, &chassis) != 0)
    return false;

  duty = raw;

  return true;
}

bool soc_temperature(int &celsius) {
  for (int sensor = 0; sensor < 4; sensor++) {
#ifdef __ORBIS__
    if (api->soc_temperature && !api->soc_temperature(sensor, &celsius))
      return true;
#endif
#ifdef __PROSPERO__
    if (sceKernelGetSocSensorTemperature(sensor, &celsius) == 0)
      return true;
#endif
  }

  return false;
}

int running_app() {
#ifdef __ORBIS__
  int app = sceSystemServiceGetAppIdOfBigApp();

  __atomic_store_n(&api->game_app, app, __ATOMIC_RELEASE);

  return app;
#endif
#ifdef __PROSPERO__
  return (int)app_pid();
#endif
}
}

#ifdef __ORBIS__

namespace {
constexpr uint32_t kFpsCeilingCentihz = 24500;
constexpr uint32_t kFpsMaxAge = 3;
}

namespace overlay_detail {
bool fps_headset(int app) {
  uint32_t sequence = __atomic_load_n(&api->fps_sequence, __ATOMIC_ACQUIRE);
  int sampled_app = api->fps_app;
  uint32_t centihz = api->fps_centihz;
  uint32_t second = api->fps_second;
  timespec now{};

  if ((sequence & 1) || clock_gettime(CLOCK_MONOTONIC, &now) ||
      sequence != __atomic_load_n(&api->fps_sequence, __ATOMIC_ACQUIRE))
    return false;

  return app > 0 && sampled_app == app && centihz == SHELLUI_FPS_HEADSET &&
         second && (uint32_t)now.tv_sec - second <= kFpsMaxAge;
}

bool fps_reading(int app, float &fps) {
  uint32_t sequence = __atomic_load_n(&api->fps_sequence, __ATOMIC_ACQUIRE);
  int sampled_app = api->fps_app;
  uint32_t centihz = api->fps_centihz;
  uint32_t second = api->fps_second;
  timespec now{};

  if ((sequence & 1) || clock_gettime(CLOCK_MONOTONIC, &now) ||
      sequence != __atomic_load_n(&api->fps_sequence, __ATOMIC_ACQUIRE))
    return false;

  if (app <= 0 || sampled_app != app || !second ||
      (uint32_t)now.tv_sec - second > kFpsMaxAge ||
      centihz > kFpsCeilingCentihz)
    return false;

  fps = (float)centihz / 100.0f;

  return true;
}
}

#endif

#ifdef __PROSPERO__

namespace {
constexpr long kHeadsetPollMs = 500;
constexpr long kHeadsetMaxAge = 8;

constexpr unsigned long kDceGetFlipStatus = 0x80308217UL;
constexpr uint64_t kDceFlipSelector = 0x10000000AULL;
constexpr uint64_t kDceFlipMask = 0x8000000000ULL;

constexpr size_t kDceStatusSize = 0x200;
constexpr size_t kDceGuardSize = 0x200;
constexpr uint8_t kDceGuardByte = 0xA5;
constexpr size_t kDceWordCount = kDceStatusSize / sizeof(uint64_t);

constexpr float kFpsCeiling = 245.0f;
constexpr double kFpsMinInterval = 0.2;
constexpr double kFpsFloor = 20.0;

uint8_t dce_status[kDceStatusSize + kDceGuardSize];

size_t guard_overrun() {
  for (size_t i = kDceGuardSize; i > 0; i--) {
    if (dce_status[kDceStatusSize + i - 1] != kDceGuardByte)
      return i;
  }

  return 0;
}

bool read_flip_count(uint64_t *out_words, size_t word_count) {
  static int dce_fd = -1;
  static bool mismatched = false;
  static bool failing = false;

  if (mismatched)
    return false;

  if (dce_fd < 0) {
    dce_fd = open("/dev/dce", O_RDWR);

    if (dce_fd < 0) {
      if (!failing) {
        failing = true;
        hen_log(WARN, "[FPS] /dev/dce is unavailable (errno %d)", errno);
      }

      return false;
    }
  }

  memset(dce_status, 0, kDceStatusSize);
  memset(dce_status + kDceStatusSize, kDceGuardByte, kDceGuardSize);

  dce_flip_query query{};

  query.selector = kDceFlipSelector;
  query.mask = kDceFlipMask;
  query.output = (uint64_t)dce_status;

  if (ioctl(dce_fd, kDceGetFlipStatus, &query) < 0) {
    if (!failing) {
      failing = true;
      hen_log(WARN,
              "[FPS] The flip counter is unavailable (errno %d), retrying",
              errno);
    }

    close(dce_fd);
    dce_fd = -1;

    return false;
  }

  if (size_t past = guard_overrun()) {
    hen_log(WARN,
            "[FPS] The display controller wrote %zu bytes past the %zu byte"
            " window, leaving FPS off",
            past, kDceStatusSize);
    mismatched = true;
    return false;
  }

  if (failing)
    hen_log(INFO, "[FPS] The flip counter is available again");

  failing = false;

  memcpy(out_words, dce_status, word_count * sizeof(uint64_t));

  return true;
}

float sample_fps() {
  static uint64_t last[kDceWordCount] = {};
  static timespec last_time = {};
  static float measured = 0.0f;
  static size_t locked = SIZE_MAX;
  static int searched = 0;

  uint64_t words[kDceWordCount] = {};

  if (!read_flip_count(words, kDceWordCount)) {
    last_time = {};
    return 0.0f;
  }

  timespec now{};

  clock_gettime(CLOCK_MONOTONIC, &now);

  if (last_time.tv_sec == 0) {
    memcpy(last, words, sizeof(words));
    last_time = now;
    return measured;
  }

  double elapsed = (double)(now.tv_sec - last_time.tv_sec) +
                   (double)(now.tv_nsec - last_time.tv_nsec) * 1e-9;

  if (elapsed < kFpsMinInterval)
    return measured;

  auto rate_of = [&](size_t i) {
    if (words[i] < last[i])
      return -1.0;

    return (double)(words[i] - last[i]) / elapsed;
  };

  if (locked == SIZE_MAX) {
    for (size_t i = 0; i < kDceWordCount; i++) {
      double rate = rate_of(i);

      if (rate < kFpsFloor || rate > kFpsCeiling)
        continue;

      locked = i;
      hen_log(INFO, "[FPS] Frame counter found at status word %zu (%.1f fps)",
              i, rate);
      break;
    }

    if (locked == SIZE_MAX && ++searched == 5)
      hen_log(WARN,
              "[FPS] No field in the %zu byte status looks like a frame"
              " counter on this firmware",
              kDceStatusSize);
  }

  if (locked != SIZE_MAX) {
    double rate = rate_of(locked);

    if (rate >= 0.0 && rate <= kFpsCeiling)
      measured = (float)rate;
  }

  memcpy(last, words, sizeof(words));
  last_time = now;

  return measured;
}
}

namespace overlay_detail {
bool fps_headset(int pid) {
  static int cached_pid = 0;
  static bool cached_open = false;
  static long checked = 0;

  const long now = (long)uptime_ms();

  if (pid == cached_pid && now - checked < kHeadsetPollMs)
    return cached_open;

  cached_pid = pid;
  checked = now;
  cached_open = false;

  FILE *file = pid > 0 ? fopen(HEADSET_FILE, "r") : nullptr;

  if (!file)
    return false;

  int recorded = 0, open = 0;
  unsigned long second = 0;

  if (fscanf(file, "%d %d %lu", &recorded, &open, &second) == 3)
    cached_open = recorded == pid && open == 1 &&
                  now / 1000 - (long)second <= kHeadsetMaxAge;

  fclose(file);

  return cached_open;
}

bool fps_reading(int app, float &fps) {
  static int last_app = -1;

  if (app != last_app) {
    uint64_t discard = 0;

    if (app > 0)
      hen_log(INFO, "[FPS] Sampling the flip counter for game pid %d", app);

    last_app = app;
    read_flip_count(&discard, 1);

    return false;
  }

  float measured = sample_fps();

  if (measured == 0.0f)
    return false;

  fps = measured;

  return true;
}
}

#endif

namespace {
constexpr int kVmSlots = 8;

bool page_stats(int vm, int type, int &total, int &free) {
  total = 0;
  free = 0;

  return get_page_table_stats &&
         get_page_table_stats(vm, type, &total, &free) != -1 && total > 0 &&
         free >= 0 && free <= total;
}
}

namespace overlay_detail {
int game_vm() {
  int best = 0;
  long most = -1;

  for (int vm = 1; vm < kVmSlots; vm++) {
    long used = 0;
    bool present = false;

    for (int type = 1; type <= 2; type++) {
      int total = 0;
      int free = 0;

      if (page_stats(vm, type, total, free)) {
        used += total - free;
        present = true;
      }
    }

    if (present && used > most) {
      most = used;
      best = vm;
    }
  }

  return best;
}

void write_memory(char *text, int vm, int type, unsigned choice) {
  int total = 0;
  int free = 0;

  if (!page_stats(vm, type, total, free))
    return;

  double used = (total - free) / 1024.0;
  double share = (total - free) * 100.0 / total;

  if (choice == 4)
    snprintf(text, kReadingSize, "%.2f GB", used);
  else if (choice == 3)
    snprintf(text, kReadingSize, "%.1f%%", share);
  else if (choice == 2)
    snprintf(text, kReadingSize, "%.2f GB / %.2f GB (%.1f%%)", used,
             total / 1024.0, share);
  else
    snprintf(text, kReadingSize, "%.2f GB / %.2f GB", used, total / 1024.0);
}
}

namespace {
constexpr int kThreadLimit = 3072;
constexpr int kCoreLimit = 16;
constexpr size_t kThreadNameSize = 64;
constexpr const char *kIdleThread = "SceIdleCpu";

thread_cpu_time thread_times[kThreadLimit];

int idle_core(uint32_t tid) {
  char name[kThreadNameSize] = {};
  const size_t prefix = strlen(kIdleThread);

  if (sceKernelGetThreadName(tid, name) || strncmp(name, kIdleThread, prefix))
    return -1;

  const char *digits = name + prefix;

  if (*digits < '0' || *digits > '9')
    return -1;

  int core = atoi(digits);

  return core < kCoreLimit ? core : -1;
}
}

namespace overlay_detail {
bool cpu_load(CpuLoad &load) {
  static uint32_t idle_tid[kCoreLimit];
  static double idle_before[kCoreLimit];
  static bool timed_before[kCoreLimit];
  static timespec before;
  static int cores = -1;

  load = {};

  if (!sceKernelGetCpuUsage || !sceKernelGetThreadName)
    return false;

  timespec now{};
  int count = kThreadLimit;

  if (clock_gettime(CLOCK_MONOTONIC, &now) ||
      sceKernelGetCpuUsage(thread_times, &count) || count <= 0)
    return false;

  if (count > kThreadLimit)
    count = kThreadLimit;

  load.threads = count;

  if (cores < 0) {
    cores = 0;

    for (int i = 0; i < count; i++) {
      int core = idle_core(thread_times[i].tid);

      if (core < 0)
        continue;

      idle_tid[core] = thread_times[i].tid;

      if (core >= cores)
        cores = core + 1;
    }
  }

  double idle_now[kCoreLimit] = {};
  bool timed_now[kCoreLimit] = {};

  for (int i = 0; i < count; i++) {
    const thread_cpu_time &thread = thread_times[i];

    for (int core = 0; core < cores; core++) {
      if (!idle_tid[core] || thread.tid != idle_tid[core])
        continue;

      idle_now[core] =
          (double)(thread.user_seconds + thread.system_seconds) +
          (double)(thread.user_microseconds + thread.system_microseconds) /
              1000000.0;
      timed_now[core] = true;
    }
  }

  double elapsed = (double)(now.tv_sec - before.tv_sec) +
                   (double)(now.tv_nsec - before.tv_nsec) / 1000000000.0;
  double sum = 0.0;
  int measured = 0;

  for (int core = 0; core < cores; core++) {
    if (!timed_now[core] || !timed_before[core] || elapsed < 0.1)
      continue;

    double idle = (idle_now[core] - idle_before[core]) / elapsed;

    idle = idle < 0.0 ? 0.0 : idle > 1.0 ? 1.0 : idle;

    sum += (1.0 - idle) * 100.0;
    measured++;
  }

  load.measured = measured > 0;
  load.average = load.measured ? (float)(sum / measured) : 0.0f;

  memcpy(idle_before, idle_now, sizeof(idle_before));
  memcpy(timed_before, timed_now, sizeof(timed_before));
  before = now;

  return true;
}
}
