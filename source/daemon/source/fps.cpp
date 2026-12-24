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

#include "daemon.h"
#include "log.h"
#include "process.h"
#include "sdk_defs.h"
#include "shellui.h"
#include "system_includes.h"

#ifdef __ORBIS__

#include <sys/ioctl.h>
#include <sys/proc.h>
#include <time.h>

namespace {
int active_app = -1;
process_info sampled_process;
uintptr_t sampled_base;
uint64_t previous_count, previous_port;
double previous_time;
double ready_since;
bool failed;
bool headset_shown;
bool reading_logged;
bool range_logged;
int announced_app = -1;
char failure_detail[96];
process_info pending_detach;
int cached_fd = -1;
uint64_t cached_port;
uintptr_t cached_base;
process_info cached_process;
double full_read_at;

constexpr double kFullReadInterval = 5;

void drop_cached_fd() {
  if (cached_fd >= 0)
    close(cached_fd);

  cached_fd = -1;
  cached_process = {};
}

bool dce_count(int fd, uint64_t port, uint64_t &count) {
  struct Packet {
    DceFlipStatus status;
    uint64_t guard[4];
  } packet{};

  DceQuery query{
      10, port, (uintptr_t)&packet.status, sizeof(packet.status), {0, 0}};

  for (auto &word : packet.guard)
    word = UINT64_C(0xa5a5a5a5a5a5a5a5);

  if (ioctl(fd, 0xc0308203UL, &query))
    return false;

  for (auto word : packet.guard)
    if (word != UINT64_C(0xa5a5a5a5a5a5a5a5)) {
      errno = EOVERFLOW;
      return false;
    }

  count = packet.status.count;

  return true;
}

bool same_process(const process_info &a, const process_info &b);

bool cached_count(const process_info &process, uint64_t &count, uint64_t &port,
                  uintptr_t &base) {
  if (cached_fd < 0 || !same_process(cached_process, process))
    return false;

  if (!dce_count(cached_fd, cached_port, count)) {
    drop_cached_fd();
    return false;
  }

  port = cached_port;
  base = cached_base;

  return true;
}

bool same_process(const process_info &a, const process_info &b) {
  return same_instance(a, b) && a.name == b.name;
}

bool sampleable(const process_info &p, bool attached = false) {
  const uint64_t transitioning = P_PPWAIT | P_WEXIT | P_WKILLED | P_INEXEC;

  if (p.process_id <= 0 || (p.flags & transitioning))
    return false;

  return attached || ((p.state == SRUN || p.state == SSLEEP) &&
                      !(p.flags & (P_TRACED | P_STOPPED)));
}

bool release_pending_trace() {
  if (pending_detach.process_id <= 0)
    return true;

  const auto processes = proc_list();

  if (processes.empty())
    return false;

  for (const auto &p : processes) {
    if (p.process_id != pending_detach.process_id)
      continue;

    if (same_instance(p, pending_detach) && (p.flags & P_TRACED) &&
        pt_detach(p.process_id, 0))
      return false;

    break;
  }

  int status = 0;

  if (waitpid(pending_detach.process_id, &status, WNOHANG) == 0)
    return false;

  pending_detach = {};

  return true;
}

process_info game_process(int app) {
  for (const auto &p : proc_list())
    if (p.app_id == app && p.tid.starts_with("CUSA"))
      return p;

  return {};
}

bool read_count(int app, const process_info &process, uint64_t &count,
                uint64_t &port, uintptr_t &base, bool &headset,
                bool headset_only = false) {
  const pid_t pid = process.process_id;

  if (pt_attach(pid)) {
    if (errno == ETIMEDOUT)
      pending_detach = process;

    return false;
  }

  int dce_fd = -1;
  const char *stage = "identity";

  failure_detail[0] = 0;

  errno = 0;

  bool ok = [&]() {
    const process_info current = game_process(app);

    if (!same_process(process, current) || !sampleable(current, true)) {
      errno = ESRCH;
      return false;
    }

    headset = headset_open(pid);

    if (headset || headset_only)
      return true;

    stage = "VideoOut module";

    uint32_t handle = 0;
    dynlib_obj_t obj{};

    if (kernel_dynlib_handle(pid, "libSceVideoOut.sprx", &handle) ||
        kernel_dynlib_obj(pid, handle, &obj)) {
      snprintf(failure_detail, sizeof(failure_detail),
               "libSceVideoOut.sprx not found");
      return false;
    }

    const intptr_t flip_status =
        kernel_dynlib_dlsym(pid, handle, "sceVideoOutGetFlipStatus");

    if (obj.textsize != 0x18000 ||
        flip_status != (intptr_t)(obj.mapbase + 0xba20)) {
      snprintf(failure_detail, sizeof(failure_detail),
               "firmware %x.%02x, text size 0x%lx, GetFlipStatus at +0x%lx",
               (kernel_get_fw_version() >> 24) & 0xff,
               (kernel_get_fw_version() >> 16) & 0xff,
               (unsigned long)obj.textsize,
               (unsigned long)(flip_status - (intptr_t)obj.mapbase));
      return false;
    }

    const uint8_t signature[] = {0x48, 0x89, 0xe2, 0xbe, 0x03, 0x82,
                                 0x30, 0xc0, 0x45, 0x31, 0xf6, 0x48,
                                 0x8b, 0x87, 0x38, 0x04, 0x00, 0x00};

    uint8_t actual[sizeof(signature)];

    if (pt_copyout(pid, obj.mapbase + 0x15a9, actual, sizeof(actual)) ||
        memcmp(actual, signature, sizeof(actual))) {
      snprintf(failure_detail, sizeof(failure_detail),
               "flip code signature differs");
      return false;
    }

    uint64_t slot[2]{}, entry[2]{}, callback = 0;
    int remote_fd = -1;

    if (pt_copyout(pid, obj.mapbase + 0x1cad0, slot, sizeof(slot)) ||
        !slot[1] || !(uint32_t)slot[0] || ((uint32_t)slot[0] & 0xff) ||
        pt_copyout(pid, slot[1], entry, sizeof(entry)) || !entry[0] ||
        !entry[1] ||
        pt_copyout(pid, entry[1] + 0x70, &callback, sizeof(callback)) ||
        callback != obj.mapbase + 0x1550 ||
        pt_copyout(pid, entry[0] + 0x438, &port, sizeof(port)) ||
        pt_copyout(pid, obj.mapbase + 0x1c034, &remote_fd, sizeof(remote_fd)) ||
        remote_fd < 0) {
      snprintf(failure_detail, sizeof(failure_detail),
               "flip port not set up yet (slot 0x%lx, fd %d)",
               (unsigned long)slot[1], remote_fd);
      return false;
    }

    stage = "DCE descriptor";

    dce_fd = (int)syscall(0x25b, pid, remote_fd);

    if (dce_fd < 0)
      return false;

    stage = "DCE status";

    if (!dce_count(dce_fd, port, count))
      return false;

    base = obj.mapbase;

    return true;
  }();

  if (ok && !headset && !headset_only && dce_fd >= 0) {
    drop_cached_fd();
    cached_fd = dce_fd;
    cached_port = port;
    cached_base = base;
    cached_process = process;
    dce_fd = -1;
  }

  int error = ok ? 0 : (errno ? errno : EIO);

  if (dce_fd >= 0 && close(dce_fd)) {
    if (!error)
      error = errno;

    ok = false;
  }

  if (pt_detach(pid, 0)) {
    pending_detach = process;

    if (!error)
      error = errno;

    ok = false;
  }

  if (!ok && !failed)
    hen_log(ERROR, "[FPS] Sample failed: pid=%d stage=%s errno=%d%s%s", pid,
            stage, error, failure_detail[0] ? ": " : "", failure_detail);

  errno = error;

  return ok;
}
}

void stop_fps() {
  drop_cached_fd();
  release_pending_trace();
  active_app = -1;
  sampled_process = {};
  sampled_base = 0;
  previous_time = 0;
  ready_since = 0;
  failed = false;
  headset_shown = false;
  reading_logged = false;
  range_logged = false;
  worker_publish_fps(-1, 0, 0);
}

constexpr double kHeadsetOpenRecheck = 5;
constexpr double kHeadsetClosedRecheck = 1;
static double headset_checked;

static void check_headset(int app) {
  if (app != active_app) {
    stop_fps();
    active_app = app;
    headset_checked = 0;
  }

  const process_info process = game_process(app);

  if (!same_process(sampled_process, process)) {
    sampled_process = process;
    headset_checked = 0;
    headset_shown = false;
    failed = false;
    worker_publish_fps(-1, 0, 0);
  }

  timespec ts{};

  if (clock_gettime(CLOCK_MONOTONIC, &ts))
    return;

  const double now = ts.tv_sec + ts.tv_nsec / 1e9;

  if (!sampleable(process))
    return;

  if (!headset_loaded(process.process_id)) {
    headset_shown = false;

    worker_publish_fps(-1, 0, 0);

    return;
  }

  const double interval =
      headset_shown ? kHeadsetOpenRecheck : kHeadsetClosedRecheck;

  if (!headset_checked || now - headset_checked >= interval) {
    uint64_t count = 0, port = 0;
    uintptr_t base = 0;
    bool headset = false;

    headset_checked = now;

    if (read_count(app, process, count, port, base, headset, true)) {
      failed = false;

      headset_shown = headset;
    } else
      failed = true;
  }

  if (headset_shown)
    worker_publish_fps(app, SHELLUI_FPS_HEADSET, (uint32_t)ts.tv_sec);
  else
    worker_publish_fps(-1, 0, 0);
}

void update_fps(unsigned options) {
  if (!release_pending_trace())
    return;

  int app = worker_game_app();

  if (app > 0 && app != announced_app) {
    const process_info game = game_process(app);

    announced_app = app;
    hen_log(INFO,
            "[FPS] Game app=%x pid=%d %s; game overlay %s, FPS counter %s", app,
            game.process_id,
            game.tid.empty() ? "(no CUSA process yet)" : game.tid.c_str(),
            (options & SHELLUI_OPTION_GAME) ? "on" : "off",
            (options & SHELLUI_OPTION_FPS) ? "on" : "off");
  } else if (app <= 0 && announced_app > 0) {
    announced_app = -1;
    hen_log(INFO, "[FPS] No game in focus; sampling stopped");
  }

  if (!(options & SHELLUI_OPTION_GAME) || app <= 0) {
    if (active_app != -1)
      stop_fps();

    return;
  }

  if (!(options & SHELLUI_OPTION_FPS)) {
    drop_cached_fd();
    check_headset(app);

    return;
  }

  if (app != active_app) {
    stop_fps();
    active_app = app;
  }

  const process_info process = game_process(app);

  if (!same_process(sampled_process, process)) {
    drop_cached_fd();
    sampled_process = process;
    sampled_base = 0;
    previous_time = 0;
    ready_since = 0;
    failed = false;
    reading_logged = false;
    range_logged = false;
    worker_publish_fps(-1, 0, 0);
  }

  timespec ts{};

  if (clock_gettime(CLOCK_MONOTONIC, &ts))
    return;

  const double now = ts.tv_sec + ts.tv_nsec / 1e9;

  if (!sampleable(process)) {
    drop_cached_fd();
    return;
  }

  if (!ready_since)
    ready_since = now;

  if (now - ready_since < 2)
    return;

  uint64_t count = 0, port = 0;
  uintptr_t base = 0;
  bool headset = false;
  bool process_failed = false;
  const bool recheck = headset_loaded(process.process_id) &&
                       now - full_read_at >= kFullReadInterval;

  if (recheck || !cached_count(process, count, port, base)) {
    full_read_at = now;

    if (process.process_id > 0 &&
        !read_count(app, process, count, port, base, headset))
      process_failed = true;
  } else {
    headset = headset_shown && headset_loaded(process.process_id);
  }

  if (process.process_id <= 0 || process_failed) {
    if (!failed)
      hen_log(ERROR,
              "[FPS] Game DCE status unavailable: app=%x pid=%d errno=%d", app,
              process.process_id, errno);

    failed = true;
    previous_time = 0;
    worker_publish_fps(-1, 0, 0);

    return;
  }

  headset_shown = headset;

  if (headset) {
    previous_time = 0;
    failed = false;

    if (!clock_gettime(CLOCK_MONOTONIC, &ts))
      worker_publish_fps(app, SHELLUI_FPS_HEADSET, (uint32_t)ts.tv_sec);

    return;
  }

  if (base != sampled_base) {
    sampled_base = base;
    previous_time = 0;
  }

  if (clock_gettime(CLOCK_MONOTONIC, &ts))
    return;

  const double sampled_at = ts.tv_sec + ts.tv_nsec / 1e9;
  double elapsed = sampled_at - previous_time;

  if (previous_time && port == previous_port && count >= previous_count &&
      elapsed >= 0.2 && elapsed <= 5) {
    double fps = (count - previous_count) / elapsed;

    if (fps <= 245) {
      if (!reading_logged) {
        reading_logged = true;
        hen_log(INFO, "[FPS] First reading %.1f fps for pid %d", fps,
                process.process_id);
      }

      worker_publish_fps(app, (uint32_t)(fps * 100 + 0.5), (uint32_t)ts.tv_sec);
    } else {
      if (!range_logged) {
        range_logged = true;
        hen_log(WARN, "[FPS] Discarded %.1f fps from pid %d (above 245)", fps,
                process.process_id);
      }

      worker_publish_fps(-1, 0, 0);
    }
  } else if (previous_time) {
    worker_publish_fps(-1, 0, 0);
  }

  previous_count = count;
  previous_port = port;
  previous_time = sampled_at;
  failed = false;
}

#endif
