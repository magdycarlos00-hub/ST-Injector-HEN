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
#include "globals.h"
#include "log.h"
#include "payload.h"
#include "process.h"
#include "sdk_defs.h"
#include "shellui.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

#ifdef __ORBIS__

#include <sys/mman.h>
#include <sys/proc.h>

std::atomic_bool daemon_stopping{false};
std::atomic_bool shellui_restarting{false};
std::atomic_bool shellui_online{false};
std::atomic_bool daemon_relaunch{false};
std::atomic_bool daemon_payload_takeover{false};
std::atomic_bool daemon_loader_reload{false};

static void stop_daemon(int) { daemon_stopping = true; }

static unsigned bounded(const config_map &settings, const std::string &key,
                        unsigned fallback, unsigned maximum) {
  int value = config_number(settings, key, (int)fallback);

  return value >= 0 && (unsigned)value <= maximum ? (unsigned)value : fallback;
}

static uint64_t shellui_options() {
  static uint64_t previous = SHELLUI_OPTION_OVERLAY | SHELLUI_OPTION_TITLE_IDS;
  config_map settings = read_config();

  previous = 0;

  for (const auto &setting : shellui_settings)
    if (config_flag(settings, setting.key))
      previous |= setting.bit;

  uint32_t colors[SHELLUI_COLOR_COUNT];

  for (unsigned i = 0; i < SHELLUI_COLOR_COUNT; ++i)
    colors[i] = bounded(settings, shellui_integer_settings[i].key,
                        shellui_integer_default(i),
                        shellui_integer_settings[i].maximum);

  worker_set_colors(colors);
  worker_set_fan(bounded(settings, "fan.target", 0, FAN_TARGET_MAX),
                 bounded(settings, "fan.stock", 0, FAN_TARGET_MAX));

  uint32_t numbers[SHELLUI_NUMBER_COUNT];

  for (unsigned i = 0; i < SHELLUI_NUMBER_COUNT; ++i)
    numbers[i] = bounded(settings, shellui_numbers[i].key,
                         config_default_number(shellui_numbers[i].key),
                         shellui_numbers[i].maximum);

  worker_set_numbers(numbers);

  return previous;
}

static constexpr int SHELLUI_REINJECT_ATTEMPTS = 24;
static constexpr unsigned SHELLUI_REINJECT_WAIT = 5;

#endif

static constexpr long SHELLUI_CRASH_WINDOW = 30;
static constexpr long SHELLUI_SETTLE_SECONDS = 10;

static process_info shell_process() {
  pid_t pid = find_proc_by_name("SceShellUI");

  if (pid > 0)
    for (const auto &p : proc_list())
      if (p.process_id == pid)
        return p;

  return {};
}

static bool shell_settled(const process_info &p) {
  const uint64_t unsafe =
      P_PPWAIT | P_WEXIT | P_WKILLED | P_INEXEC | P_TRACED | P_STOPPED;

  return p.process_id > 0 && !(p.flags & unsafe) &&
         (p.state == SRUN || p.state == SSLEEP) &&
         time(nullptr) - p.start_seconds >= SHELLUI_SETTLE_SECONDS;
}

#ifdef __ORBIS__

static void *shellui_thread(void *) {
  int reinject_attempt = 1;
  bool first_injection = true;
  process_info lost_shell;

  while (!daemon_stopping) {
    bool active = shellui_active();
    bool ready = active && adopt_shellui();

    for (int retry = 0; active && !ready && retry < 3; ++retry) {
      sleep(2);
      active = shellui_active();
      ready = active && adopt_shellui();
    }

    if (active && !ready) {
      const pid_t stuck = find_proc_by_name("SceShellUI");

      hen_log(ERROR,
              "[ShellUI] Existing worker does not answer; restarting "
              "SceShellUI (pid %d) to inject a fresh one",
              (int)stuck);

      if (stop_shellui()) {
        worker_forget();
        continue;
      }

      if (stuck > 0)
        kill(stuck, SIGKILL);

      sleep(2);
      continue;
    }

    if (!active && reinject_attempt) {
      if (rest_active()) {
        sleep(1);
        continue;
      }

      process_info current = shell_process();

      if (same_instance(current, lost_shell) || !shell_settled(current)) {
        if (++reinject_attempt > SHELLUI_REINJECT_ATTEMPTS) {
          hen_log(WARN,
                  "[ShellUI] No settled replacement SceShellUI after %d "
                  "checks; leaving it alone",
                  SHELLUI_REINJECT_ATTEMPTS);
          return nullptr;
        }

        hen_log(WARN, "[ShellUI] Waiting for a settled SceShellUI (%d/%d)",
                reinject_attempt - 1, SHELLUI_REINJECT_ATTEMPTS);
        sleep(SHELLUI_REINJECT_WAIT);
        continue;
      }
    }

    if (!active) {
      std::vector<uint8_t> elf;

      if (first_injection)
        arm_disc_pass();

      first_injection = false;
      worker_set_options(shellui_options());
      ready = read_payload(ASSETS_DIR "shellui.elf", elf) &&
              inject_shellui(elf.data(), elf.size());

      if (ready)
        LOG_PUTS("[ShellUI] Injected shellui.elf into SceShellUI");
    }

    if (!ready) {
      stop_fps();

      if (!reinject_attempt) {
        hen_log(ERROR,
                "[ShellUI] Injection did not complete (errno=%d, %s); leaving "
                "SceShellUI as it is",
                errno, strerror(errno));

        return nullptr;
      }

      if (++reinject_attempt > SHELLUI_REINJECT_ATTEMPTS) {
        hen_log(ERROR,
                "[ShellUI] SceShellUI did not accept a worker after %d "
                "attempts; leaving it alone",
                SHELLUI_REINJECT_ATTEMPTS);
        return nullptr;
      }

      hen_log(WARN, "[ShellUI] SceShellUI is not ready yet; retrying (%d/%d)",
              reinject_attempt - 1, SHELLUI_REINJECT_ATTEMPTS);
      sleep(SHELLUI_REINJECT_WAIT);
      continue;
    }

    reinject_attempt = 0;
    shellui_online = true;

    bool worker_lost = false;
    const process_info injected_shell = shell_process();
    const long injected_at = uptime_ms() / 1000;

    while (!daemon_stopping && !shellui_restarting) {
      const uint64_t options = shellui_options();

      worker_set_options(options);

      if (rest_pending())
        stop_fps();
      else
        update_fps(options);

      worker_flush_logs();
      sleep(1);

      if (!shellui_active()) {
        const long lived = uptime_ms() / 1000 - injected_at;
        const process_info current = shell_process();
        const bool resting = rest_active();

        hen_log(ERROR,
                "[ShellUI] Worker is gone %lds after injection (system state "
                "%d); SceShellUI was pid=%d, now pid=%d state=%d flags=%#llx",
                lived, sceSystemStateMgrGetCurrentState(),
                (int)injected_shell.process_id, (int)current.process_id,
                current.state, (unsigned long long)current.flags);

        if (resting)
          hen_log(INFO,
                  "[ShellUI] The console is resting; SceShellUI is injected "
                  "again once it wakes");

        if (lived < SHELLUI_CRASH_WINDOW && !resting) {
          hen_log(ERROR,
                  "[ShellUI] SceShellUI did not survive injection on this "
                  "firmware; leaving it stock until the next load");
          stop_fps();
          shellui_online = false;
          worker_forget();

          return nullptr;
        }

        lost_shell = injected_shell;
        worker_lost = true;
        break;
      }
    }

    stop_fps();

    if (shellui_restarting.exchange(false) || worker_lost) {
      shellui_online = false;

      if (!stop_shellui()) {
        hen_log(ERROR, "[ShellUI] Restart aborted: worker cleanup failed");
        return nullptr;
      }

      worker_forget();

      if (worker_lost)
        reinject_attempt = 1;
    }
  }

  stop_fps();
  shellui_online = false;

  return nullptr;
}

#endif

#ifdef __PROSPERO__

static constexpr int SHELLUI_INJECT_ATTEMPTS = 3;
static constexpr unsigned SHELLUI_INJECT_RETRY_DELAY = 5;
static constexpr unsigned SHELLUI_READY_WAIT = 30;

static void wait_for_drives(const std::string &tid, pid_t pid,
                            std::string &mounted_sandbox,
                            std::string &mounted_tid) {
  const int DRIVE_WAIT_SECONDS = 30;

  if (!config_enabled("mounts.external"))
    return;

  for (int wait = 0; wait <= DRIVE_WAIT_SECONDS && !rest_pending(); wait++) {
    if (!drives_pending(tid))
      return;

    const std::string sandbox = mount_drives_for_app(tid);

    if (!sandbox.empty()) {
      mounted_sandbox = sandbox;
      mounted_tid = tid;
    }

    if (!drives_pending(tid) || app_pid() != pid)
      return;

    sleep(1);
  }

  hen_log(WARN,
          "[Mounts] Drives were not ready for %s after %d seconds; loading the "
          "plugins anyway",
          tid.c_str(), DRIVE_WAIT_SECONDS);
}

static void *app_thread(void *) {
  pid_t last_pid = app_pid();
  std::string mounted_sandbox;
  std::string mounted_tid;

  const int STABLE_SECONDS = 10;
  const int GAME_SETTLE_SECONDS = 15;
  const int PLUGIN_WAIT_SECONDS = 30;

  while (true) {
    if (rest_pending()) {
      mounted_sandbox.clear();
      mounted_tid.clear();
      sleep(1);
      continue;
    }

    pid_t current_pid = app_pid();
    std::string current_tid = app_tid();
    const process_info running = front_app();

    if (time(nullptr) - running.start_seconds >= GAME_SETTLE_SECONDS)
      warm_cheats(current_tid);

    mount_data_everywhere();

    bool want_mounts =
        current_tid != SHELLUI_TID && config_enabled("mounts.external");

    if (!mounted_sandbox.empty() &&
        (!want_mounts || current_tid != mounted_tid)) {
      unmount_drives_in(mounted_sandbox);

      mounted_sandbox.clear();
      mounted_tid.clear();
    }

    reap_sandboxes(mounted_sandbox);

    if (want_mounts) {
      const std::string sandbox = mount_drives_for_app(current_tid);

      if (!sandbox.empty()) {
        mounted_sandbox = sandbox;
        mounted_tid = current_tid;
      }
    }

    if (current_pid != -1 && current_pid != last_pid) {
      int stable_count = 0;

      while (stable_count < STABLE_SECONDS && !rest_pending()) {
        sleep(1);
        mount_data_everywhere();

        pid_t new_pid = app_pid();

        if (new_pid != current_pid) {
          current_pid = new_pid;
          stable_count = 0;
        } else
          stable_count++;
      }

      if (rest_pending())
        continue;

      std::string tid = app_tid();

      reap_sandboxes(mounted_sandbox);

      if (tid != SHELLUI_TID &&
          (tid.starts_with("CUSA") || tid.starts_with("PPSA"))) {
        hen_log(INFO, "[Monitor] Target game detected: %s (PID %d)",
                tid.c_str(), current_pid);

        char hook_path[64];

        snprintf(hook_path, sizeof(hook_path), SYS_TMP "hooks_%s.bin",
                 tid.c_str());

        if (path_exists(hook_path))
          remove(hook_path);

        std::vector<plugin_binding> bindings = plugin_bindings();

        int flagged = 0;
        int loaded = 0;
        bool drives_waited = false;

        for (const plugin_binding &binding : bindings) {
          if (plugin_auto_titles(&binding).empty())
            continue;

          flagged++;

          if (!plugin_auto(&binding, tid)) {
            hen_log(WARN, "[Plugins] %s is flagged for %s, skipping %s",
                    binding.path.c_str(), plugin_auto_text(&binding).c_str(),
                    tid.c_str());
            continue;
          }

          if (!drives_waited) {
            drives_waited = true;
            wait_for_drives(tid, current_pid, mounted_sandbox, mounted_tid);
          }

          bool visible = false;

          for (int wait = 0;
               wait < PLUGIN_WAIT_SECONDS && !visible && !rest_pending();
               wait++) {
            mount_data_everywhere();

            std::string inside = app_sandbox_path(tid, binding.path);

            visible = !inside.empty() && path_exists(inside.c_str());

            if (!visible)
              sleep(1);
          }

          if (!visible) {
            hen_log(WARN, "[Plugins] %s never appeared inside %s, skipping",
                    binding.path.c_str(), tid.c_str());
            continue;
          }

          make_plugin_executable(binding.path);

          const PluginCall call =
              load_plugin(current_pid, binding.path.c_str());

          log_plugin_call("load", binding.path, current_pid, call);

          if (call.done)
            loaded++;
        }

        hen_log(INFO,
                "[Plugins] %d of %d flagged plugin(s) loaded into %s"
                " (%lu binding(s) in plugins.ini)",
                loaded, flagged, tid.c_str(), (unsigned long)bindings.size());
      }

      std::string unjail_path =
          "/mnt/sandbox/download/" + tid + "/etahen_jailbreak";

      if (path_exists(unjail_path.c_str()))
        ipc_send(UNJAIL_APP, {});

      last_pid = current_pid;
    }

    sleep(1);
  }

  return nullptr;
}

std::atomic_bool shellui_restart_requested{false};

static constexpr const char *shellui_worker_file = SYS_TMP "shellui_worker.txt";

static bool worker_current(const process_info &shell, uint64_t fingerprint) {
  FILE *file = fopen(shellui_worker_file, "r");

  if (!file)
    return false;

  long long pid = 0, born = 0;
  unsigned long long recorded = 0;
  const bool read = fscanf(file, "%lld %lld %llx", &pid, &born, &recorded) == 3;

  fclose(file);

  process_info noted;

  noted.process_id = (pid_t)pid;
  noted.born_microseconds = born;

  return read && same_instance(noted, shell) && recorded == fingerprint;
}

static void note_image(const ElfImage &image) {
  if (image.pid <= 0 || !image.base || !image.size)
    return;

  char path[96];

  snprintf(path, sizeof(path), SYS_TMP "shellui_image_%lx.txt",
           (unsigned long)image.base);

  FILE *file = fopen(path, "w");

  if (!file)
    return;

  fprintf(file, "%d %lx %zx %lx %zx %lx %zx %lx %zx %lx\n", (int)image.pid,
          (unsigned long)image.base, image.size, (unsigned long)image.support,
          image.support_size, (unsigned long)image.stager, image.stager_size,
          (unsigned long)image.data, image.data_size,
          (unsigned long)image.stop);
  fclose(file);
}

static void note_worker(const process_info &shell, uint64_t fingerprint) {
  FILE *file = fopen(shellui_worker_file, "w");

  if (!file)
    return;

  fprintf(file, "%lld %lld %llx\n", (long long)shell.process_id,
          (long long)shell.born_microseconds, (unsigned long long)fingerprint);
  fclose(file);
}

static bool worker_started() {
  for (unsigned waited = 0; waited < SHELLUI_READY_WAIT; ++waited) {
    if (path_exists(SHELLUI_READY_MARKER))
      return true;

    sleep(1);
  }

  return path_exists(SHELLUI_READY_MARKER);
}

static void *shellui_thread(void *) {
  mkdir("/user/devbin", 0777);
  mkdir("/user/devlog", 0777);

  bool restarted = path_exists(DAEMON_RESTART_MARKER);

  remove(DAEMON_RESTART_MARKER);

  if (!restarted)
    launch_by_uri("pshomeui:navigateToHome?bootCondition=psButton");

  process_info injected{};
  process_info announced = restarted ? shell_process() : process_info{};
  long injected_at = 0;
  bool first = !restarted;
  int failures = 0;

  while (true) {
    const process_info shell = shell_process();

    if (shell.process_id <= 0 || same_instance(shell, injected)) {
      sleep(1);
      continue;
    }

    if (!same_instance(shell, announced)) {
      announced = shell;
      failures = 0;

      if (injected.process_id > 0) {
        const bool requested = shellui_restart_requested.exchange(false);
        const long lived = uptime_ms() / 1000 - injected_at;

        hen_log(INFO,
                "[ShellUI] SceShellUI restarted (pid %d -> %d, %lds after "
                "injection%s)",
                (int)injected.process_id, (int)shell.process_id, lived,
                requested ? ", requested" : "");

        if (!requested && injected_at && lived < SHELLUI_CRASH_WINDOW) {
          hen_log(ERROR,
                  "[ShellUI] SceShellUI did not survive injection; leaving it "
                  "stock until the next load");
          return nullptr;
        }
      }
    }

    if (rest_pending() || !shell_settled(shell)) {
      sleep(1);
      continue;
    }

    if (first)
      arm_disc_pass();

    first = false;

    std::vector<uint8_t> shellui_elf;
    const bool loaded = read_payload(ASSETS_DIR "shellui.elf", shellui_elf);
    const uint64_t fingerprint =
        loaded ? fnv_hash(shellui_elf.data(), shellui_elf.size()) : 0;

    if (loaded && worker_current(shell, fingerprint)) {
      injected = shell;
      injected_at = 0;
      touch_file(SHELLUI_READY_MARKER);
      continue;
    }

    ElfImage image;

    const pid_t shell_pid = find_proc_by_name("SceShellUI");

    remove(SHELLUI_READY_MARKER);

    bool ok = loaded && !shellui_elf.empty() && shell_pid >= 0 &&
              inject_elf(shell_pid, shellui_elf.data(), shellui_elf.size(),
                         true, &image);

    hen_log(INFO, "[ShellUI] %s SceShellUI pid %d",
            ok ? "Injected into" : "Could not inject into",
            (int)shell.process_id);

    if (!ok && loaded && worker_started()) {
      hen_log(WARN,
              "[ShellUI] The worker started in SceShellUI pid %d even "
              "though the injection reported a failure; keeping it",
              (int)shell.process_id);
      ok = true;
    }

    if (!ok && loaded && ++failures < SHELLUI_INJECT_ATTEMPTS) {
      hen_log(WARN, "[ShellUI] Trying again in %us (attempt %d of %d)",
              SHELLUI_INJECT_RETRY_DELAY, failures + 1,
              SHELLUI_INJECT_ATTEMPTS);
      sleep(SHELLUI_INJECT_RETRY_DELAY);
      continue;
    }

    failures = 0;

    if (ok) {
      note_worker(shell, fingerprint);
      note_image(image);
    }

    injected = shell;
    injected_at = uptime_ms() / 1000;
    sleep(1);
  }

  return nullptr;
}

static void *server_thread(void *) {
  while (true) {
    IpcListeners listeners;

    if (!ipc_listen(listeners)) {
      sleep(1);
      continue;
    }

    hen_log(PASS, "[IPC] Listening on port %u, ShellUI on 127.0.0.1:%u", PORT,
            LOCAL_PORT);

    ipc_serve(listeners);

    ipc_close(listeners);

    sleep(1);
  }

  return nullptr;
}

#endif

int main() {
  hen_tmp_prepare();
  sceKernelSetProcessName(NAME " Daemon");

  set_logger([](const char *line) { hen_log(INFO, "%s", line); });

#ifdef __ORBIS__
  hen_log_init("daemon");
#endif

  hen_log(INFO, "[Daemon] %s build %s starting; IPC ports %d and %d (local)",
          version_name, build_number, PORT, LOCAL_PORT);

  init_plugins_ini();

  start_rest_watch();

  start_early_load_watch();

  start_zombie_reaper();

#ifdef __ORBIS__
  signal(SIGPIPE, SIG_IGN);
  signal(SIGCHLD, SIG_DFL);
  signal(SIGTERM, stop_daemon);
  signal(SIGINT, stop_daemon);

  IpcListeners listeners;
  bool listening = false;

  for (int attempt = 0; attempt < 20 && !listening; ++attempt) {
    if (attempt)
      sleep(1);

    listening = ipc_listen(listeners);
  }

  if (!listening) {
    LOG_PERROR("IPC bind");
    return 1;
  }
#endif
#ifdef __PROSPERO__
  signal(SIGCHLD, SIG_IGN);
#endif

#ifdef __ORBIS__
  pid_t own_pid = getpid();

  write_asset(SYS_TMP "daemon.pid", reinterpret_cast<const uint8_t *>(&own_pid),
              sizeof(own_pid));
  block_updates();

  bool inject_enabled = config_enabled("debug.inject_shellui");
  pthread_t injector;

  if (inject_enabled &&
      pthread_create(&injector, nullptr, shellui_thread, nullptr)) {
    daemon_stopping = true;
    ipc_close(listeners);

    return 1;
  }

  start_services();
  sync_clock_at_start();
  update_fan_control();
  mkdir(PKGS_DIR, 0755);
#endif
#ifdef __PROSPERO__
  user_service_param param{};

  param.priority = KERNEL_PRIO_FIFO_HIGHEST;
  sceUserServiceInitialize(&param);
  sceNetCtlInit();

  if (!path_exists(DAEMON_RESTART_MARKER)) {
    for (const char *key : {"debug.dump_rnps", "debug.log_regmgr"}) {
      if (config_enabled(key) && !toggle_config(key, 0))
        hen_log(INFO, "[Daemon] Turned %s off for this load", key);
    }
  }

  if (config_enabled("debug.inject_shellui"))
    spawn_thread(shellui_thread);
  else
    hen_log(INFO, "[Daemon] ShellUI injection is off (debug.inject_shellui)");

  spawn_thread(server_thread);

#endif

  start_pkg_server();

#ifdef __PROSPERO__

  spawn_thread(app_thread);
  spawn_thread(headset_thread);

  sleep(5);

  start_services();
  start_etahen_ipc();

  sync_clock_at_start();
  reap_sandboxes();
  mount_data_everywhere();

#endif

  autoload_payloads();
  apply_elfldr_setting();
  start_update_check();

#ifdef __PROSPERO__

  touch_file(DAEMON_READY_MARKER);

  while (true)
    sleep(1);
#endif
#ifdef __ORBIS__
  if (!inject_enabled)
    hen_log(INFO, "[Daemon] ShellUI injection is disabled by marker");

  for (;;) {
    ipc_serve(listeners);

    if (daemon_stopping) {
      if (daemon_payload_takeover && daemon_loader_reload) {
        std::vector<uint8_t> image;

        ipc_close(listeners);

        bool handed_off = start_elfldr(true, true) &&
                          read_payload(ASSETS_DIR "daemon.elf", image) &&
                          relay_elf(image.data(), image.size());

        if (handed_off)
          break;

        hen_log(FAIL, "[Payload] Loader or daemon restart failed after "
                      "reload; keeping this daemon running");
        daemon_stopping = false;
        daemon_payload_takeover = false;
        daemon_loader_reload = false;

        while (!ipc_listen(listeners))
          sleep(1);

        continue;
      }

      break;
    }

    ipc_close(listeners);

    while (!daemon_stopping && !ipc_listen(listeners))
      sleep(1);

    if (listeners.network >= 0)
      hen_log(PASS, "[IPC] Listening again on ports %d and %d", PORT,
              LOCAL_PORT);
  }

  daemon_stopping = true;
  stop_pkg_server();
  ipc_close(listeners);

  if (inject_enabled)
    pthread_join(injector, nullptr);

  if (daemon_payload_takeover)
    _exit(1);

  if (daemon_relaunch) {
    std::vector<uint8_t> image;
    bool sent = read_payload(ASSETS_DIR "daemon.elf", image) &&
                relay_elf(image.data(), image.size());

    LOG_PUTS(sent ? "[Daemon] Restart handed to the loader"
                  : "[Daemon] Restart could not be handed to the loader");
  }
#endif

  return 0;
}
