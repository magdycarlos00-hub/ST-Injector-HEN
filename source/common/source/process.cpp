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

#include "process.h"
#include "log.h"
#include "sdk_defs.h"
#include "shellui.h"
#include "system.h"
#include "system_includes.h"

#include <map>
#include <mutex>
#include <set>
#include <sys/param.h>
#include <sys/sysctl.h>
#include <sys/user.h>

static bool read_app_info(pid_t pid, app_info &app) {
#ifdef __ORBIS__
  return !sceKernelGetAppInfo(pid, &app);
#else
  sceKernelGetAppInfo(pid, &app);

  return true;
#endif
}

#ifdef __PROSPERO__

struct app_identity {
  int app_id = -1;
  std::string tid;
  std::string name;
  int64_t first_seen_ms = 0;
  bool settled = false;
};

using identity_key = std::pair<pid_t, int64_t>;

static std::mutex identity_lock;
static std::map<identity_key, app_identity> identities;

static identity_key identity_of(const process_info &info) {
  return std::make_pair(info.process_id, info.born_microseconds);
}

static void resolve_identity(process_info &info) {
  const identity_key key = identity_of(info);

  {
    std::lock_guard<std::mutex> guard(identity_lock);
    auto found = identities.find(key);

    if (found != identities.end() && found->second.settled &&
        found->second.name == info.name && !(info.flags & P_INEXEC)) {
      info.app_id = found->second.app_id;
      info.tid = found->second.tid;

      return;
    }
  }

  app_info app{};

  if (!read_app_info(info.process_id, app))
    return;

  info.app_id = app.AppId;
  info.tid.assign(app.TitleId, strnlen(app.TitleId, sizeof(app.TitleId)));

  const int64_t now = uptime_ms();
  std::lock_guard<std::mutex> guard(identity_lock);
  app_identity &entry = identities[key];

  if (!entry.first_seen_ms || entry.name != info.name)
    entry.first_seen_ms = now;

  entry.app_id = info.app_id;
  entry.tid = info.tid;
  entry.name = info.name;
  entry.settled = !info.tid.empty() || now - entry.first_seen_ms >= 20000;
}

static void forget_departed(const std::vector<process_info> &list) {
  std::set<identity_key> present;

  for (const process_info &info : list)
    present.insert(identity_of(info));

  std::lock_guard<std::mutex> guard(identity_lock);

  std::erase_if(identities, [&](const auto &entry) {
    return present.count(entry.first) == 0;
  });
}

#else

static void resolve_identity(process_info &info) {
  app_info app{};

  if (!read_app_info(info.process_id, app))
    return;

  info.app_id = app.AppId;
  info.tid.assign(app.TitleId, strnlen(app.TitleId, sizeof(app.TitleId)));
}

static void forget_departed(const std::vector<process_info> &) {}

#endif

static constexpr int64_t instance_tolerance_us = 1000000;

static bool read_boot_time(int64_t &micros) {
  int mib[] = {CTL_KERN, KERN_BOOTTIME};
  struct timeval boot {};
  size_t size = sizeof(boot);

  if (sysctl(mib, 2, &boot, &size, nullptr, 0))
    return false;

  micros = (int64_t)boot.tv_sec * 1000000 + boot.tv_usec;

  return true;
}

int64_t process_age_ms(const process_info &info) {
  struct timespec now {};

  clock_gettime(CLOCK_REALTIME, &now);

  const int64_t micros = ((int64_t)now.tv_sec - info.start_seconds) * 1000000 +
                         (now.tv_nsec / 1000 - info.start_microseconds);

  return micros / 1000;
}

bool same_instance(const process_info &a, const process_info &b) {
  const int64_t gap = a.born_microseconds - b.born_microseconds;

  return a.process_id > 0 && a.process_id == b.process_id &&
         gap > -instance_tolerance_us && gap < instance_tolerance_us;
}

static std::vector<process_info> query_processes(int what, int arg,
                                                 bool with_app_info = true) {
  int mib[] = {CTL_KERN, KERN_PROC, what, arg};
  size_t size = 0;

  if (sysctl(mib, 4, nullptr, &size, nullptr, 0))
    return {};

  std::vector<uint8_t> buffer(size + sizeof(kinfo_proc) * 16);
  int64_t boot = 0;
  bool boot_stable = false;

  for (int attempt = 0; attempt < 3; ++attempt) {
    int64_t before = 0;
    int64_t after = 0;
    const bool have_boot = read_boot_time(before);

    size = buffer.size();

    if (sysctl(mib, 4, buffer.data(), &size, nullptr, 0))
      return {};

    if (!have_boot)
      break;

    boot = before;

    if (read_boot_time(after) && after == before) {
      boot_stable = true;
      break;
    }
  }

  std::vector<process_info> list;

  for (size_t offset = 0; offset + sizeof(kinfo_proc) <= size;) {
    const auto *ki =
        reinterpret_cast<const kinfo_proc *>(buffer.data() + offset);
    size_t record_size = ki->ki_structsize > 0 ? (size_t)ki->ki_structsize : 0;

    if (record_size < sizeof(kinfo_proc) || record_size > size - offset)
      break;

    if (ki->ki_stat != 5) {
      process_info info;

      info.process_id = ki->ki_pid;
      info.parent_id = ki->ki_ppid;
      info.start_seconds = ki->ki_start.tv_sec;
      info.start_microseconds = ki->ki_start.tv_usec;
      info.born_microseconds = info.start_seconds * 1000000 +
                               info.start_microseconds -
                               (boot_stable ? boot : 0);
      info.state = ki->ki_stat;
      info.flags = ki->ki_flag;
      info.wmesg.assign(ki->ki_wmesg,
                        strnlen(ki->ki_wmesg, sizeof(ki->ki_wmesg)));
      info.lockname.assign(ki->ki_lockname,
                           strnlen(ki->ki_lockname, sizeof(ki->ki_lockname)));
      info.name.assign(ki->ki_comm, strnlen(ki->ki_comm, sizeof(ki->ki_comm)));
      info.thread_name.assign(ki->ki_tdname,
                              strnlen(ki->ki_tdname, sizeof(ki->ki_tdname)));

      if (with_app_info)
        resolve_identity(info);

      list.push_back(std::move(info));
    }

    offset += record_size;
  }

  if (with_app_info && what == KERN_PROC_PROC)
    forget_departed(list);

  return list;
}

std::vector<process_info> proc_list() {
  return query_processes(KERN_PROC_PROC, 0);
}

std::vector<process_info> proc_list_light() {
  return query_processes(KERN_PROC_PROC, 0, false);
}
process_info get_process(pid_t pid) {
  if (pid <= 0)
    return {};

  for (process_info &info : query_processes(KERN_PROC_PID, pid))
    if (info.process_id == pid)
      return std::move(info);

  return {};
}

bool is_stopped(pid_t pid) {
  const process_info info = get_process(pid);

  return info.process_id <= 0 || info.state == SSTOP ||
         (info.flags & P_STOPPED);
}

template <typename F> static process_info find_in_proc_list(F &&predicate) {
  for (const auto &p : proc_list())
    if (predicate(p))
      return p;

  return {};
}

static bool emulator_helper(const process_info &p) {
  static const char helper[] = "ps2-emu-compiler";

  return p.name.compare(0, sizeof(helper) - 1, helper) == 0;
}

bool valid_title_id(const std::string &tid) {
  if (tid.size() != 9)
    return false;

  for (size_t i = 0; i < tid.size(); ++i)
    if (i < 4 ? (tid[i] < 'A' || tid[i] > 'Z') : (tid[i] < '0' || tid[i] > '9'))
      return false;

  return true;
}

std::string proc_name(pid_t pid) {
  ProcInfo info;

  return get_proc_by_pid(pid, info) ? info.name : std::string();
}

std::string proc_tid(pid_t pid) {
  app_info app{};

  if (!read_app_info(pid, app))
    return {};

  return std::string(app.TitleId, strnlen(app.TitleId, sizeof(app.TitleId)));
}

#ifdef __ORBIS__

process_info front_app() {
  int app = sceSystemServiceGetAppIdOfBigApp();

  if (app <= 0)
    return {};

  return find_in_proc_list([&](const auto &p) {
    return p.app_id == app && valid_title_id(p.tid) && p.tid != "NPXS20001" &&
           p.name.compare(0, 3, "Sce") != 0 && !emulator_helper(p);
  });
}

#endif

#ifdef __PROSPERO__

std::string app_tid() {
  char tid[16]{};
  int appId = sceSystemServiceGetAppIdOfRunningBigApp();

  if (appId < 0 || sceSystemServiceGetAppTitleId(appId, tid) != 0 ||
      tid[0] == '\0')
    return SHELLUI_TID;

  return std::string(tid);
}

pid_t app_pid() {
  std::string tid = app_tid();

  return find_in_proc_list([&](const process_info &p) {
           return p.tid == tid && !emulator_helper(p);
         })
      .process_id;
}

bool is_app_running() { return app_tid() != SHELLUI_TID; }

process_info front_app() {
  std::string tid = app_tid();

  if (tid == SHELLUI_TID)
    return {};

  process_info app = find_in_proc_list([&](const process_info &p) {
    return p.tid == tid && !emulator_helper(p);
  });

  app.tid = tid;
  app.app_id = sceSystemServiceGetAppIdOfRunningBigApp();

  return app;
}

bool kill_process(const char *name) {
  int pid = find_proc_by_name(name);

  if (pid <= 0)
    return true;

  for (int i = 0; i < 100; i++) {
    pid = find_proc_by_name(name);

    if (pid <= 0)
      return true;

    kill(pid, SIGKILL);
    usleep(10000);
  }

  hen_log(ERROR, "[Process] Could not kill %s (%d), it is not reapable", name,
          pid);

  return false;
}

#endif
