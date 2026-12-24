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

#include "config.h"
#include "daemon.h"
#include "log.h"
#include "payload.h"
#include "process.h"
#include "system.h"
#include "system_includes.h"

#include "plugins_internal.h"
#include <deque>
#include <memory>
#include <set>
#include <sys/ptrace.h>

using namespace plugin_detail;

static constexpr int64_t early_load_min_age_ms = 1000;
static constexpr int64_t early_load_give_up_ms = 8000;
static constexpr int64_t early_load_attempt_ms = 1000;
static constexpr useconds_t early_load_step_us = 2000;
static constexpr useconds_t early_load_retry_us = 20000;
static constexpr useconds_t early_load_scan_us = 10000;
static constexpr int64_t early_load_title_wait_ms = 5000;

#ifdef __ORBIS__

static constexpr int early_load_attempts_max = 2;

#endif

#ifdef __PROSPERO__

static bool plugin_visible(const process_info &game, const std::string &path) {
  std::string inside = app_sandbox_path(game.tid, path);

  if (!inside.empty() && path_exists(inside.c_str()))
    return true;

  mount_data_now(game.tid);

  if (config_enabled("mounts.external"))
    mount_drives_now(game.tid);

  inside = app_sandbox_path(game.tid, path);

  return !inside.empty() && path_exists(inside.c_str());
}

static void mount_drives_early(const process_info &game, bool wait) {
  if (!config_enabled("mounts.external"))
    return;

  do {
    mount_drives_now(game.tid);

    if (!wait || !drives_pending(game.tid) || refreshed(game).process_id <= 0)
      return;

    usleep(early_load_step_us);
  } while (process_age_ms(game) < early_load_give_up_ms);
}

#endif

#if !(defined(__PROSPERO__))

static bool plugin_visible(const process_info &, const std::string &) {
  return true;
}

static void mount_drives_early(const process_info &, bool) {}

#endif

static bool early_ready(const process_info &game, const process_info &now) {
  return now.name != "SceSysCore.elf" &&
         process_age_ms(game) >= early_load_min_age_ms &&
#ifdef __ORBIS__
         game_ready(now) &&
#endif
         get_module_handle(game.process_id, "libkernel.sprx") &&
         get_module_handle(game.process_id, "libSceLibcInternal.sprx");
}

static constexpr uintptr_t user_space_end = 0x800000000000;
static constexpr uintptr_t main_module_floor = 0x400000;
static constexpr unsigned entry_wait_ms = 15000;
static constexpr unsigned entry_stop_ms = 2000;
static constexpr unsigned entry_visible_ms = 3000;
static constexpr useconds_t entry_poll_us = 1000;
static constexpr size_t entry_scratch_size = 0x1000;
static constexpr size_t entry_patch_size = 2;

#ifdef __PROSPERO__

static constexpr unsigned entry_settle_ms = 1500;
static constexpr unsigned entry_settle_step_ms = 50;
static constexpr int entry_reattach_tries = 5;
static constexpr uint8_t entry_spin[entry_patch_size] = {0xeb, 0xfe};

#endif

struct entry_stop {
  pid_t pid = -1;
  uintptr_t entry = 0;
  uint8_t original[entry_patch_size] = {};
  int protection = 0;
  bool attached = false;
  bool patched = false;
};

static bool exec_finished(const process_info &now) {
#ifdef __ORBIS__
  static constexpr uint64_t busy = P_INEXEC | P_WEXIT | P_WKILLED | P_PPWAIT;
#else
  static constexpr uint64_t busy = P_INEXEC | P_WEXIT | P_WKILLED;
#endif

  return now.name != "SceSysCore.elf" && !(now.flags & busy);
}

static constexpr uint64_t hold_grace_ms = 5000;
static std::atomic<pid_t> held_pid{-1};
static std::atomic<uint64_t> held_until{0};

pid_t held_game_pid() {
  return uptime_ms() < held_until.load() ? held_pid.load() : -1;
}

static unsigned ms_until(uint64_t deadline) {
  const uint64_t now = uptime_ms();

  return now >= deadline ? 0 : (unsigned)(deadline - now);
}

static uintptr_t main_entry(pid_t pid) {
  const intptr_t entry = kernel_dynlib_entry_addr(pid, 0);
  const intptr_t base = kernel_dynlib_mapbase_addr(pid, 0);

  if (entry <= 0)
    return 0;

  const uintptr_t floor = base > 0 ? (uintptr_t)base : main_module_floor;
  uintptr_t address = (uintptr_t)entry;

  if (address < floor)
    address += floor;

  return address < user_space_end ? address : 0;
}

static int wait_stop(pid_t pid, unsigned timeout_ms, int &signal) {
  const uint64_t deadline = uptime_ms() + timeout_ms;

  for (;;) {
    int status = 0;
    const pid_t result = waitpid(pid, &status, WNOHANG);

    if (result == pid) {
      if (!WIFSTOPPED(status))
        return -1;

      signal = WSTOPSIG(status);

      return 1;
    }

    if (result < 0 && errno != EINTR)
      return -1;

    if (!ms_until(deadline))
      return 0;

    usleep(entry_poll_us);
  }
}

#ifdef __ORBIS__

static constexpr uintptr_t entry_trap_advance = 0;
static constexpr uint64_t debug_first_enable = 0x1;
static constexpr uint64_t debug_first_bits = 0xf0003;
static constexpr size_t parent_scan_start = 0x100;
static constexpr size_t parent_scan_slots = 0x40;
static constexpr unsigned attach_wait_ms = 5000;

static bool entry_break(pid_t pid, uintptr_t address) {
  struct dbreg debug {};

  if (ptrace(PT_GETDBREGS, pid, (caddr_t)&debug, 0))
    return false;

  debug.dr[0] = address;
  debug.dr[6] = 0;
  debug.dr[7] =
      (debug.dr[7] & ~debug_first_bits) | (address ? debug_first_enable : 0);

  return !ptrace(PT_SETDBREGS, pid, (caddr_t)&debug, 0);
}

static void entry_restore(entry_stop &stop) {
  if (!stop.patched)
    return;

  stop.patched = false;

  if (!entry_break(stop.pid, 0))
    hen_log(ERROR, "[Plugins] PID %d: could not clear the stop at 0x%lx: %s",
            stop.pid, (unsigned long)stop.entry, strerror(errno));
}

static bool entry_arm(entry_stop &stop) {
  stop.patched = entry_break(stop.pid, stop.entry);

  if (!stop.patched)
    hen_log(ERROR, "[Plugins] PID %d: could not place the stop at 0x%lx: %s",
            stop.pid, (unsigned long)stop.entry, strerror(errno));

  return stop.patched;
}

static size_t parent_slot(const int32_t *before, const int32_t *after,
                          pid_t parent) {
  size_t slot = 0;
  int found = 0;

  for (size_t index = 0; index < parent_scan_slots; index++)
    if (before[index] != parent && after[index] == parent) {
      slot = parent_scan_start + index * sizeof(int32_t);
      found++;
    }

  return found == 1 ? slot : 0;
}

static bool hold_attach(pid_t pid) {
  const pid_t parent = get_process(pid).parent_id;
  const unsigned long proc = kernel_get_proc(pid);
  int32_t before[parent_scan_slots] = {};
  int32_t after[parent_scan_slots] = {};
  const bool scanned =
      proc && parent > 0 &&
      !kernel_copyout(proc + parent_scan_start, before, sizeof(before));

  if (ptrace(PT_ATTACH, pid, 0, 0))
    return false;

  const size_t slot =
      scanned && !kernel_copyout(proc + parent_scan_start, after, sizeof(after))
          ? parent_slot(before, after, parent)
          : 0;
  const uint64_t deadline = uptime_ms() + attach_wait_ms;
  bool again = false;

  for (;;) {
    int signal = 0;
    const int stopped = wait_stop(pid, 0, signal);

    if (stopped > 0)
      return true;

    const process_info now = get_process(pid);

    if (stopped < 0 || now.process_id <= 0) {
      errno = ESRCH;

      return false;
    }

    if (!again && !(now.flags & P_TRACED)) {
      again = true;

      if (!slot) {
        hen_log(WARN,
                "[Plugins] PID %d: the trace was dropped at the end of exec "
                "and its parent field was not found",
                pid);
        errno = ETIMEDOUT;

        return false;
      }

      int32_t kept = parent;
      int32_t seen = 0;

      ptrace(PT_ATTACH, pid, 0, 0);
      kernel_copyin(&kept, proc + slot, sizeof(kept));
      kernel_copyout(proc + slot, &seen, sizeof(seen));
      hen_log(seen == parent ? INFO : ERROR,
              "[Plugins] PID %d: the trace was dropped at the end of exec; "
              "attached again, parent %d at +0x%zx reads %d",
              pid, (int)parent, slot, (int)seen);
    }

    if (!ms_until(deadline)) {
      errno = ETIMEDOUT;

      return false;
    }

    usleep(entry_poll_us);
  }
}

#else

static constexpr uintptr_t entry_trap_advance = 1;
static constexpr uint8_t entry_trap = 0xcc;

static bool entry_write(const entry_stop &stop, const uint8_t *bytes) {
  kernel_mprotect(stop.pid, stop.entry, entry_patch_size,
                  PROT_READ | PROT_WRITE | PROT_EXEC);

  const bool written =
      !pt_copyin(stop.pid, bytes, stop.entry, entry_patch_size);

  kernel_mprotect(stop.pid, stop.entry, entry_patch_size,
                  stop.protection > 0 ? stop.protection
                                      : PROT_READ | PROT_EXEC);

  return written;
}

static void entry_restore(entry_stop &stop) {
  if (!stop.patched)
    return;

  stop.patched = false;

  if (!entry_write(stop, stop.original))
    hen_log(ERROR, "[Plugins] PID %d: could not put back the bytes at 0x%lx",
            stop.pid, (unsigned long)stop.entry);
}

static bool entry_arm(entry_stop &stop) {
  const pid_t pid = stop.pid;
  const uintptr_t entry = stop.entry;
  uint8_t seen = 0;

  stop.protection = kernel_get_vmem_protection(pid, entry, 1);

  if (pt_copyout(pid, entry, stop.original, entry_patch_size)) {
    hen_log(FAIL, "[Plugins] PID %d: entry 0x%lx is not readable: %s", pid,
            (unsigned long)entry, strerror(errno));
    return false;
  }

  stop.patched = true;

  const uint8_t placed[entry_patch_size] = {entry_trap, stop.original[1]};

  if (!entry_write(stop, placed) || pt_copyout(pid, entry, &seen, 1) ||
      seen != entry_trap) {
    hen_log(ERROR, "[Plugins] PID %d: could not place the stop at 0x%lx", pid,
            (unsigned long)entry);
    return false;
  }

  return true;
}

static bool hold_attach(pid_t pid) { return !pt_attach(pid); }

#endif

static void entry_release(entry_stop &stop) {
  entry_restore(stop);

  if (stop.attached && pt_detach(stop.pid, 0))
    hen_log(ERROR, "[Plugins] PID %d: detach failed: %s", stop.pid,
            strerror(errno));

  stop.attached = false;
}

static bool entry_wait(entry_stop &stop, struct reg &regs) {
  const pid_t pid = stop.pid;
  const uint64_t deadline = uptime_ms() + entry_wait_ms;
  int resume = SIGCONT;

  for (;;) {
    if (pt_continue(pid, resume)) {
      hen_log(ERROR, "[Plugins] PID %d: could not resume toward its entry: %s",
              pid, strerror(errno));
      return false;
    }

    int signal = 0;
    const int stopped = wait_stop(pid, ms_until(deadline), signal);

    if (stopped < 0) {
      hen_log(INFO, "[Plugins] PID %d ended before reaching its entry", pid);
      stop.attached = false;
      stop.patched = false;

      return false;
    }

    if (!stopped) {
      hen_log(FAIL, "[Plugins] PID %d did not reach its entry in %u ms", pid,
              entry_wait_ms);
      kill(pid, SIGSTOP);

      int ignored = 0;

      if (wait_stop(pid, entry_stop_ms, ignored) <= 0) {
        hen_log(WARN,
                "[Plugins] PID %d did not stop when asked; the stop at 0x%lx "
                "stays in place",
                pid, (unsigned long)stop.entry);
        stop.attached = false;
        stop.patched = false;
      }

      return false;
    }

    if (!pt_getregs(pid, &regs) && signal == SIGTRAP &&
        regs.r_rip == stop.entry + entry_trap_advance)
      return true;

    resume = signal == SIGTRAP || signal == SIGSTOP ? 0 : signal;
  }
}

static void free_stalled(pid_t pid) {
  kill(pid, SIGCONT);

  for (int attempt = 0; attempt < 20; attempt++) {
    const process_info now = get_process(pid);

    if (now.process_id <= 0 || !(now.flags & P_TRACED)) {
      hen_log(WARN,
              "[Plugins] PID %d is not traced any more (state %d flags 0x%lx)",
              pid, now.state, (unsigned long)now.flags);
      return;
    }

    if (!pt_detach(pid, 0)) {
      hen_log(WARN, "[Plugins] PID %d detached after the attach stalled", pid);
      return;
    }

    kill(pid, SIGCONT);
    usleep(100000);
  }

  hen_log(WARN, "[Plugins] PID %d is still traced after the attach stalled",
          pid);
}

static bool stop_at_entry(entry_stop &stop, struct reg &regs) {
  if (!hold_attach(stop.pid)) {
    const int error = errno;

    hen_log(ERROR,
            "[Plugins] PID %d: could not attach to hold it at its entry: %s",
            stop.pid, strerror(error));

    if (error == ETIMEDOUT)
      free_stalled(stop.pid);

    return false;
  }

  stop.attached = true;

  if (!entry_arm(stop) || !entry_wait(stop, regs))
    return false;

  regs.r_rip = stop.entry;

  if (pt_setregs(stop.pid, &regs) && pt_setregs(stop.pid, &regs)) {
    hen_log(ERROR, "[Plugins] PID %d: could not step back onto its entry: %s",
            stop.pid, strerror(errno));
    return false;
  }

  entry_restore(stop);

  return true;
}

#ifdef __PROSPERO__

static bool entry_park(entry_stop &stop) {
  if (!entry_write(stop, entry_spin)) {
    hen_log(ERROR, "[Plugins] PID %d: could not park its main thread at 0x%lx",
            stop.pid, (unsigned long)stop.entry);
    return false;
  }

  stop.patched = true;

  if (pt_detach(stop.pid, 0)) {
    hen_log(ERROR, "[Plugins] PID %d: detach failed while parking: %s",
            stop.pid, strerror(errno));
    return false;
  }

  stop.attached = false;

  return true;
}

static void entry_unpark(entry_stop &stop, const process_info &game) {
  for (unsigned waited = 0; waited < entry_settle_ms;
       waited += entry_settle_step_ms) {
    if (!same_instance(get_process(stop.pid), game)) {
      stop.patched = false;
      return;
    }

    usleep(entry_settle_step_ms * 1000);
  }

  for (int attempt = 0; attempt < entry_reattach_tries && !stop.attached;
       attempt++) {
    stop.attached = !pt_attach(stop.pid);

    if (!stop.attached)
      usleep(100000);
  }

  if (!stop.attached) {
    hen_log(ERROR,
            "[Plugins] PID %d: could not stop it again, its main thread stays "
            "parked at 0x%lx",
            stop.pid, (unsigned long)stop.entry);
    return;
  }

  struct reg regs {};

  if (!pt_getregs(stop.pid, &regs) && regs.r_rip != stop.entry)
    hen_log(WARN, "[Plugins] PID %d: its main thread is at 0x%lx, not at 0x%lx",
            stop.pid, (unsigned long)regs.r_rip, (unsigned long)stop.entry);
}

#endif

static PluginCall start_module(pid_t pid, const std::string &path,
                               uintptr_t scratch, uint32_t &handle) {
  PluginCall call{};

  if (path.size() >= entry_scratch_size) {
    call.failure = PluginFailure::BadPath;
    return call;
  }

  const intptr_t loader = pt_resolve(pid, "sceKernelLoadStartModule");

  if (loader <= 0) {
    call.failure = PluginFailure::NoLoader;
    return call;
  }

  const uint64_t args[6] = {scratch};
  intptr_t result = -1;

  if (pt_copyin(pid, path.c_str(), scratch, path.size() + 1) ||
      pt_call(pid, loader, args, &result)) {
    call.failure = PluginFailure::TimedOut;
    return call;
  }

  const int32_t started = (int32_t)result;

  if (started <= 0) {
    call.result = started;
    call.failure = PluginFailure::Rejected;
    return call;
  }

  call.done = true;
  handle = (uint32_t)started;

  return call;
}

static void enter_plugin(pid_t pid, uint32_t handle, PluginCall &call) {
  const intptr_t entry = kernel_dynlib_dlsym(pid, handle, "plugin_load");

  if (entry <= 0)
    return;

  const uint64_t none[6] = {};
  intptr_t result = -1;

  if (pt_call(pid, entry, none, &result)) {
    call.failure = PluginFailure::TimedOut;
    return;
  }

  call.entered = true;
  call.result = (int32_t)result;
}

static bool visible_within(const process_info &game, const std::string &path,
                           unsigned timeout_ms) {
  const uint64_t deadline = uptime_ms() + timeout_ms;

  while (!plugin_visible(game, path)) {
    if (!ms_until(deadline))
      return false;

    usleep(early_load_step_us);
  }

  return true;
}

struct started_plugin {
  const std::string *path = nullptr;
  uint32_t handle = 0;
  PluginCall call{};
};

struct held_plugins {
  intptr_t scratch = 0;
  std::vector<started_plugin> started;
  bool settle = false;
};

static void start_held(const process_info &game,
                       const std::vector<std::string> &paths,
                       held_plugins &held, bool load) {
  const pid_t pid = game.process_id;

  if (load) {
    held.scratch = pt_mmap(pid, 0, entry_scratch_size, PROT_READ | PROT_WRITE,
                           MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (held.scratch <= 0) {
      hen_log(FAIL, "[Plugins] PID %d: no room to stage the plugin path: %s",
              pid, strerror(errno));
      held.scratch = 0;

      return;
    }
  }

  for (const std::string &path : paths) {
    if (plugin_loaded(pid, path.c_str()))
      continue;

    if (!visible_within(game, path, entry_visible_ms)) {
      hen_log(FAIL,
              "[Plugins] %s never appeared inside %s before the game's "
              "entry",
              path.c_str(), game.tid.c_str());
      continue;
    }

    if (!load)
      continue;

    make_plugin_executable(path);

    started_plugin plugin;

    plugin.path = &path;
    plugin.call =
        start_module(pid, path, (uintptr_t)held.scratch, plugin.handle);

    if (plugin.call.done) {
      held.settle = held.settle ||
                    kernel_dynlib_dlsym(pid, plugin.handle, "plugin_load") > 0;
      held.started.push_back(plugin);
      continue;
    }

    log_plugin_call("entry load", path, pid, plugin.call);

    if (plugin.call.failure == PluginFailure::TimedOut)
      break;
  }
}

static void enter_held(pid_t pid, held_plugins &held) {
  if (held.scratch > 0)
    pt_munmap(pid, held.scratch, entry_scratch_size);

  for (started_plugin &plugin : held.started) {
    enter_plugin(pid, plugin.handle, plugin.call);
    log_plugin_call("entry load", *plugin.path, pid, plugin.call);

    if (plugin.call.failure == PluginFailure::TimedOut)
      break;
  }
}

static constexpr size_t launcher_image_max = 0x100000;
static constexpr size_t launcher_page = 0x4000;
static constexpr size_t launcher_path_max = 128;
static const std::string launcher_name = "eboot.bin";
static const std::string launcher_folder = "/app0/";
static const std::string launcher_suffix = ".elf";

static std::string launcher_target(pid_t pid) {
  dynlib_obj_t module{};

  if (get_process(pid).name != launcher_name ||
      kernel_dynlib_obj(pid, 0, &module) || !module.mapbase ||
      !module.mapsize || module.mapsize > launcher_image_max)
    return {};

  std::string image(module.mapsize, '\0');

  for (size_t at = 0; at < image.size(); at += launcher_page)
    pt_copyout(pid, (intptr_t)(module.mapbase + at), &image[at],
               std::min(launcher_page, image.size() - at));

  for (size_t at = image.find(launcher_folder); at != std::string::npos;
       at = image.find(launcher_folder, at + 1)) {
    const std::string path = image.c_str() + at;

    if (path.size() > launcher_folder.size() + launcher_suffix.size() &&
        path.size() < launcher_path_max &&
        !path.compare(path.size() - launcher_suffix.size(),
                      launcher_suffix.size(), launcher_suffix))
      return path;
  }

  return {};
}

static bool load_before_main(const process_info &game,
                             const std::vector<std::string> &paths,
                             bool &loaded) {
  const pid_t pid = game.process_id;
  uintptr_t entry = 0;

  while (!entry) {
    if (process_age_ms(game) >= early_load_give_up_ms) {
      hen_log(FAIL, "[Plugins] PID %d: no main module entry within %lld ms",
              pid, (long long)early_load_give_up_ms);
      return false;
    }

    const process_info now = get_process(pid);

    if (!same_instance(now, game))
      return true;

    if (exec_finished(now))
      entry = main_entry(pid);

    if (!entry)
      usleep(early_load_step_us);
  }

  entry_stop stop;
  struct reg regs {};

  stop.pid = pid;
  stop.entry = entry;

  if (!stop_at_entry(stop, regs)) {
    entry_release(stop);

    return false;
  }

  const std::string target = launcher_target(pid);

  if (!target.empty()) {
    entry_release(stop);

    hen_log(INFO,
            "[Plugins] PID %d only starts %s; its plugins load at the entry of "
            "that program",
            pid, target.c_str());

    return true;
  }

  held_pid = pid;
  held_until = UINT64_MAX;

  mount_drives_early(game, false);

  held_plugins held;

  start_held(game, paths, held, true);

#ifdef __PROSPERO__
  const bool unjailed = held.settle && !app_is_unjailed(pid);

  if (unjailed)
    unjail_app(pid);

  if (held.settle && entry_park(stop))
    entry_unpark(stop, game);

  if (unjailed && app_is_unjailed(pid))
    rejail_app(pid);
#endif

  if (stop.attached)
    enter_held(pid, held);
  else if (!held.started.empty())
    hen_log(ERROR,
            "[Plugins] PID %d: could not stop it again to call plugin_load",
            pid);

  entry_release(stop);

  held_until = uptime_ms() + hold_grace_ms;

  hen_log(INFO, "[Plugins] PID %d released %lld ms after launch", pid,
          (long long)process_age_ms(game));

  loaded = true;

  return true;
}

static constexpr uint64_t restart_window_ms = 5000;
static constexpr int restart_limit = 2;

struct restart_guard {
  std::string tid;
  int64_t stamp = 0;
  uint64_t released = 0;
  int quick = 0;
  bool blocked = false;
};

static restart_guard entry_guard;

static int64_t plugins_stamp(const std::vector<std::string> &paths) {
  int64_t stamp = 0;

  for (const std::string &path : paths) {
    struct stat info {};

    if (!stat(path.c_str(), &info))
      stamp += (int64_t)info.st_mtime + (int64_t)info.st_size;
  }

  return stamp;
}

static bool entry_allowed(const process_info &game,
                          const std::vector<std::string> &paths) {
  restart_guard &guard = entry_guard;
  const int64_t stamp = plugins_stamp(paths);

  if (guard.tid != game.tid || guard.stamp != stamp) {
    guard = {};
    guard.tid = game.tid;
    guard.stamp = stamp;
  } else if (guard.released &&
             uptime_ms() - guard.released < restart_window_ms) {
    guard.quick++;
  } else {
    guard.quick = 0;
  }

  guard.released = 0;

  if (guard.blocked)
    return false;

  if (guard.quick < restart_limit)
    return true;

  guard.blocked = true;
  hen_log(WARN,
          "[Plugins] %s restarted itself %d times right after its plugins "
          "loaded at its entry; they load after start-up for this game until "
          "a plugin file changes",
          game.tid.c_str(), guard.quick);
  notify("%s kept restarting with its plugins loaded at start-up; they now "
         "load a moment later",
         game.tid.c_str());

  return false;
}

static void early_load(const process_info &game) {
  const pid_t pid = game.process_id;
  std::vector<std::string> paths;

  for (const plugin_binding &binding : plugin_bindings())
    if (!plugin_auto_titles(&binding).empty() &&
        plugin_auto(&binding, game.tid))
      paths.push_back(binding.path);

  if (paths.empty()) {
    mount_drives_early(game, true);

    return;
  }

  bool loaded = false;

  if (entry_allowed(game, paths) && load_before_main(game, paths, loaded)) {
    if (loaded)
      entry_guard.released = uptime_ms();

    return;
  }

  bool ready = false;

  while (!ready && process_age_ms(game) < early_load_give_up_ms) {
    const process_info now = refreshed(game);

    if (now.process_id <= 0)
      return;

    ready = early_ready(game, now);

    if (!ready)
      usleep(early_load_step_us);
  }

  if (!ready)
    return;

  mount_drives_early(game, false);

  for (const std::string &path : paths) {
    if (!plugin_visible(game, path))
      continue;

    make_plugin_executable(path);

    PluginCall call{};
#ifdef __ORBIS__
    int attempts = 0;
#endif

    while (!call.done) {
      const int64_t left = early_load_give_up_ms - process_age_ms(game);
      const process_info now = refreshed(game);

      if (left < 500 || now.process_id <= 0)
        break;

#ifdef __ORBIS__
      if (!game_ready(now)) {
        usleep(early_load_retry_us);
        continue;
      }

      if (attempts >= early_load_attempts_max)
        break;

      attempts++;
#endif

      call = load_plugin(pid, path.c_str(),
                         (unsigned)std::min(left, early_load_attempt_ms));

#ifdef __ORBIS__
      if (!call.done && !settle_game(now))
        return;
#endif

      if (!call.done)
        usleep(early_load_retry_us);
    }

    log_plugin_call("early load", path, pid, call);
  }
}

static pthread_mutex_t early_jobs_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t early_jobs_ready = PTHREAD_COND_INITIALIZER;
static std::deque<process_info> early_jobs;

static void *early_load_worker(void *) {
  while (true) {
    pthread_mutex_lock(&early_jobs_lock);

    while (early_jobs.empty())
      pthread_cond_wait(&early_jobs_ready, &early_jobs_lock);

    const process_info game = early_jobs.front();

    early_jobs.pop_front();
    pthread_mutex_unlock(&early_jobs_lock);

    early_load(game);
  }

  return nullptr;
}

static void start_early_load(const process_info &game) {
  pthread_mutex_lock(&early_jobs_lock);
  early_jobs.push_back(game);
  pthread_mutex_unlock(&early_jobs_lock);
  pthread_cond_signal(&early_jobs_ready);
}

static void *early_load_watch(void *) {
  std::set<std::pair<pid_t, int64_t>> resolved;
  bool primed = false;

  while (true) {
    std::set<std::pair<pid_t, int64_t>> present;

    for (process_info &info : proc_list_light()) {
      const std::pair<pid_t, int64_t> key(info.process_id,
                                          info.born_microseconds);

      present.insert(key);

      if (resolved.count(key))
        continue;

      if (!primed) {
        resolved.insert(key);
        continue;
      }

      info.tid = proc_tid(info.process_id);

      if (info.tid.empty()) {
        if (process_age_ms(info) > early_load_title_wait_ms)
          resolved.insert(key);

        continue;
      }

      resolved.insert(key);

      if (info.process_id > 0 &&
          (info.tid.starts_with("CUSA") || info.tid.starts_with("PPSA")))
        start_early_load(info);
    }

    for (auto entry = resolved.begin(); entry != resolved.end();)
      entry = present.count(*entry) ? std::next(entry) : resolved.erase(entry);

    primed = true;
    usleep(early_load_scan_us);
  }

  return nullptr;
}

void start_early_load_watch() {
  if (spawn_thread(early_load_worker))
    spawn_thread(early_load_watch);
}
