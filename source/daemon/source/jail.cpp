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
#include "system.h"
#include "system_includes.h"

#include <map>
#include <mutex>

int reap_zombies() {
  static constexpr time_t zombie_grace_seconds = 2;
  static std::map<pid_t, time_t> seen;
  int mib[] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
  size_t size = 0;

  if (sysctl(mib, 4, nullptr, &size, nullptr, 0))
    return 0;

  std::vector<uint8_t> buffer(size + sizeof(kinfo_proc) * 16);

  size = buffer.size();

  if (sysctl(mib, 4, buffer.data(), &size, nullptr, 0))
    return 0;

  const pid_t self = getpid();
  const time_t now = time(nullptr);
  std::vector<pid_t> present;
  int collected = 0;

  for (size_t offset = 0; offset + sizeof(kinfo_proc) <= size;) {
    const auto *ki =
        reinterpret_cast<const kinfo_proc *>(buffer.data() + offset);
    size_t record_size = ki->ki_structsize > 0 ? (size_t)ki->ki_structsize : 0;

    if (record_size < sizeof(kinfo_proc) || record_size > size - offset)
      break;

    if (ki->ki_ppid == self && ki->ki_stat == 5) {
      const pid_t pid = ki->ki_pid;
      const auto inserted = seen.emplace(pid, now);
      const time_t first = inserted.first->second;

      present.push_back(pid);

      if (now - first >= zombie_grace_seconds) {
        int status = 0;

        if (waitpid(pid, &status, WNOHANG) == pid)
          collected++;
      }
    }

    offset += record_size;
  }

  for (auto it = seen.begin(); it != seen.end();)
    it = std::find(present.begin(), present.end(), it->first) != present.end()
             ? std::next(it)
             : seen.erase(it);

  return collected;
}

static std::map<pid_t, proc_creds *> saved_jail_creds;
static std::mutex jail_mutex;

bool app_is_unjailed(pid_t pid) {
  std::lock_guard<std::mutex> lock(jail_mutex);

  return saved_jail_creds.count(pid) != 0;
}

static process_info jail_target(pid_t override_pid) {
  if (override_pid > 0) {
    process_info app{};

    app.process_id = override_pid;
    app.tid = proc_tid(override_pid);

    return app;
  }

  process_info app = front_app();

#ifdef __ORBIS__
  if (app.process_id > 0)
    return app;

  const int app_id = sceSystemServiceGetAppIdOfBigApp();

  for (const process_info &candidate : proc_list()) {
    if (app_id < 0 || candidate.app_id != app_id)
      continue;

    if (app_id > 0 && valid_title_id(candidate.tid) &&
        candidate.tid != "NPXS20001") {
      app.process_id = candidate.process_id;
      app.app_id = app_id;
      app.tid = candidate.tid;
    }

    break;
  }
#endif

  return app;
}

void unjail_app(pid_t override_pid, bool announce) {
  std::lock_guard<std::mutex> lock(jail_mutex);

  const process_info app = jail_target(override_pid);

  if (app.process_id <= 0) {
    hen_log(WARN, "[Jail] No foreground application process found");

    if (announce)
      notify("No foreground application found to unjail");

    return;
  }

  if (saved_jail_creds.count(app.process_id)) {
    if (announce)
      notify("[%s] Already unjailed (PID %d)", app.tid.c_str(), app.process_id);

    return;
  }

  proc_creds *creds = jailbreak_process(app.process_id);

  if (!creds) {
    hen_log(ERROR, "[Jail] Could not unjail %s (PID %d)", app.tid.c_str(),
            app.process_id);

    if (announce)
      notify("Could not unjail %s (PID %d)", app.tid.c_str(), app.process_id);

    return;
  }

  saved_jail_creds.emplace(app.process_id, creds);
  hen_log(PASS, "[Jail] Unjailed %s (PID %d)", app.tid.c_str(),
          (int)app.process_id);

  if (announce)
    notify("[%s] Un-jailed (PID %d)", app.tid.c_str(), app.process_id);
}

void rejail_app(pid_t override_pid, bool announce) {
  std::lock_guard<std::mutex> lock(jail_mutex);

  const process_info app = jail_target(override_pid);

  if (app.process_id <= 0) {
    hen_log(WARN, "[Jail] No foreground application process found");

    if (announce)
      notify("No foreground application found to rejail");

    return;
  }

  auto saved = saved_jail_creds.find(app.process_id);

  if (saved == saved_jail_creds.end()) {
    hen_log(WARN, "[Jail] PID %d has no saved jail state", app.process_id);

    if (announce)
      notify("[%s] No saved jail state (PID %d)", app.tid.c_str(),
             app.process_id);

    return;
  }

  proc_creds *old_creds = saved->second;

  if (!jail_process(app.process_id, old_creds)) {
    hen_log(ERROR, "[Jail] Could not restore original credentials for PID %d",
            app.process_id);

    if (announce)
      notify("Could not restore credentials for PID %d", app.process_id);

    return;
  }

  hen_log(PASS, "[Jail] Rejailed %s (PID %d)", app.tid.c_str(),
          (int)app.process_id);

  if (announce)
    notify("[%s] Re-jailed (PID %d)", app.tid.c_str(), app.process_id);

  release_creds(old_creds);
  saved_jail_creds.erase(saved);
}
