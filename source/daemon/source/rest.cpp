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
#include "hooks.h"
#include "log.h"
#include "payload.h"
#include "process.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"

#ifdef __ORBIS__
#include "kstuff.h"
#endif

static constexpr int64_t kNeverRestedSeconds = 120;
static constexpr int64_t kAwakeSettleSeconds = 10;
static constexpr int64_t kAwakeUserWaitSeconds = 60;
static constexpr int64_t kSuspendGapSeconds = 20;

static std::atomic_bool resting{false};
static std::atomic<int64_t> resting_since{0};

static int64_t uptime_seconds() {
  struct timespec now {};

  return clock_gettime(CLOCK_MONOTONIC, &now) ? 0 : (int64_t)now.tv_sec;
}

static bool rest_state(int state) { return state == 300 || state == 500; }

#ifdef __ORBIS__
static constexpr const char *kPausedServices[] = {"ftpsrv.elf", "klogsrv.elf",
                                                  "websrv.elf", "shsrv.elf",
                                                  "rpcsrv.elf", "gdbsrv.elf"};
static constexpr size_t kPausedServiceCount =
    sizeof(kPausedServices) / sizeof(kPausedServices[0]);

static std::atomic<pid_t> paused_services[kPausedServiceCount];

static std::atomic<pid_t> rest_loader{0};

static void log_loader(const char *when) {
  bool seen = false;

  for (const process_info &process : proc_list_light()) {
    if (process.name != "elfldr.elf" && process.process_id != rest_loader)
      continue;

    seen = true;
    rest_loader = process.process_id;

    hen_log(INFO,
            "[Rest] Loader %s: elfldr.elf pid %d state %d flags %#llx wait "
            "'%s' lock '%s' thread '%s'",
            when, (int)process.process_id, process.state,
            (unsigned long long)process.flags, process.wmesg.c_str(),
            process.lockname.c_str(), process.thread_name.c_str());
  }

  if (!seen)
    hen_log(WARN, "[Rest] Loader %s: no elfldr.elf process (last pid %d %s)",
            when, (int)rest_loader.load(),
            rest_loader > 0 && !kill(rest_loader, 0) ? "still exists"
                                                     : "is gone");

  if (!port_open(ELFLDR_PORT))
    hen_log(WARN, "[Rest] Loader %s: port %d refuses connections", when,
            ELFLDR_PORT);
}

static void pause_services() {
  for (size_t i = 0; i < kPausedServiceCount; ++i) {
    pid_t pid = find_proc_by_name(kPausedServices[i]);

    paused_services[i] = 0;

    if (pid <= 0 || pid == getpid() || kill(pid, SIGSTOP))
      continue;

    paused_services[i] = pid;
    hen_log(INFO, "[Rest] Paused %s (pid %d) until the console is awake",
            kPausedServices[i], (int)pid);
  }
}

static void continue_services() {
  for (size_t i = 0; i < kPausedServiceCount; ++i) {
    pid_t pid = paused_services[i].exchange(0);

    if (pid <= 0 || find_proc_by_name(kPausedServices[i]) != pid)
      continue;

    if (kill(pid, SIGCONT))
      hen_log(ERROR, "[Rest] Could not continue %s (pid %d): errno=%d",
              kPausedServices[i], (int)pid, errno);
  }
}

static void release_stale_pauses() {
  for (const char *name : kPausedServices) {
    pid_t pid = find_proc_by_name(name);

    if (pid > 0 && pid != getpid())
      kill(pid, SIGCONT);
  }
}

static void *revive_after_rest(void *) {
  for (int attempt = 0; attempt < 12 && !rest_active(); ++attempt) {
    sleep(attempt ? 5 : 3);

    if (revive_services())
      break;
  }

  log_loader("after services revived");

  return nullptr;
}
#endif

static bool user_signed_in() {
  int user = -1;
  int result = sceUserServiceGetForegroundUser(&user);

#ifdef __ORBIS__
  static bool initialized;

  if (result < 0 && !initialized) {
    user_service_params init{0x100};

    initialized = true;
    sceUserServiceInitialize(&init);
    result = sceUserServiceGetForegroundUser(&user);
  }
#endif

  return result == 0 && user != -1;
}

bool rest_pending() { return resting.load(); }

bool rest_active() {
  return resting.load() || rest_state(sceSystemStateMgrGetCurrentState());
}

void prepare_for_rest(const char *why) {
  if (resting.exchange(true))
    return;

  resting_since = uptime_seconds();
  hen_log(INFO,
          "[Rest] %s; releasing drives and pausing until the console wakes",
          why);

#ifdef __ORBIS__
  stop_fps();
  log_loader("before rest");
  pause_services();
  sync_external_drives(false);
#endif
#ifdef __PROSPERO__
  unmount_sandboxes();
#endif
}

static void resume_after_rest(const char *why) {
  resting = false;
  hen_log(INFO, "[Rest] %s; resuming", why);

#ifdef __ORBIS__
  log_loader("after wake");
  continue_services();

  spawn_thread(revive_after_rest);

  kstuff_set_logger([](const char *line) { hen_log(INFO, "%s", line); });
  kstuff_set_patch_hook(record_patch);

  if (kstuff_reapply_shellcore())
    hen_log(ERROR, "[Rest] ShellCore patches were not re-checked: errno=%d",
            errno);
#endif
}

static void *rest_watch(void *) {
  bool rested = false;
  int64_t awake_since = 0;
  int64_t clock_offset = time(nullptr) - uptime_seconds();

  for (;;) {
    const int state = sceSystemStateMgrGetCurrentState();
    const int64_t now = uptime_seconds();
    const int64_t offset = time(nullptr) - now;

    if (offset - clock_offset > kSuspendGapSeconds) {
      hen_log(INFO, "[Rest] The console was suspended for about %lld s",
              (long long)(offset - clock_offset));
      rested = true;
    }

    clock_offset = offset;

    if (rest_state(state)) {
      rested = true;
      awake_since = 0;
      prepare_for_rest("The console is going to rest");
    } else if (resting && !rested) {
      if (now - resting_since > kNeverRestedSeconds) {
        awake_since = 0;
        resume_after_rest("The console never went to rest");
      }
    } else if (resting) {
      if (!awake_since)
        awake_since = now;

      if (now - awake_since >= kAwakeSettleSeconds &&
          (user_signed_in() || now - awake_since >= kAwakeUserWaitSeconds)) {
        rested = false;
        awake_since = 0;
        resume_after_rest("The console is awake");
      }
    } else {
      rested = false;
    }

    usleep(250000);
  }

  return nullptr;
}

void start_rest_watch() {
#ifdef __ORBIS__
  release_stale_pauses();
#endif

  spawn_thread(rest_watch);
}
