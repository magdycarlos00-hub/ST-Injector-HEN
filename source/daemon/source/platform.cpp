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
#include "shellui.h"
#include "system.h"
#include "system_includes.h"

#include <poll.h>

bool spawn_thread(void *(*entry)(void *)) {
  pthread_t thread;

  if (pthread_create(&thread, nullptr, entry, nullptr)) {
    hen_log(ERROR, "[Daemon] A worker thread could not be started");
    return false;
  }

  pthread_detach(thread);

  return true;
}

bool daemon_should_stop() {
#ifdef __ORBIS__
  return daemon_stopping;
#endif
#ifdef __PROSPERO__
  return false;
#endif
}

static void *zombie_reaper(void *) {
  static constexpr useconds_t reaper_interval_us = 500000;

  while (!daemon_should_stop()) {
    reap_zombies();
    usleep(reaper_interval_us);
  }

  return nullptr;
}

void start_zombie_reaper() { spawn_thread(zombie_reaper); }

void daemon_idle() {
  update_fan_control();

#ifdef __ORBIS__
  static std::string mount_error;

  if (rest_pending())
    return;

  run_pending_autoload();

  std::string result = sync_external_drives(config_enabled("mounts.external"));
  bool failed = !result.empty() && result[0] != '{';

  if (failed && result != mount_error)
    hen_log(INFO, "[Mounts] %s", result.c_str());

  mount_error = failed ? result : "";

  autoload_plugins();
#endif
}

bool restart_allowed(bool daemon, std::string &message) {
#ifdef __ORBIS__
  if (!shellui_online || shellui_restarting || daemon_stopping) {
    message = "ShellUI worker is unavailable or restarting";
    return false;
  }

  if (daemon && !config_enabled("services.elfldr")) {
    message = "Enable ELF Loader before restarting the daemon";
    return false;
  }
#endif

  std::vector<uint8_t> image;

  if (!read_payload(daemon ? ASSETS_DIR "daemon.elf" : ASSETS_DIR "shellui.elf",
                    image) ||
      !elf_valid(image.data(), image.size())) {
    message = "Restart image is missing or invalid";
    return false;
  }

  message = daemon ? "Daemon restart accepted" : "ShellUI reload accepted";

  return true;
}

void restart_now(bool daemon) {
#ifdef __ORBIS__
  if (daemon) {
    daemon_relaunch = true;
    daemon_stopping = true;
  } else {
    shellui_restarting = true;
  }
#endif

#ifdef __PROSPERO__
  if (!daemon) {
    shellui_restart_requested = true;
    kill_process("SceShellUI");

    return;
  }

  touch_file(DAEMON_RESTART_MARKER);

  if (!run_payload(NAME " Daemon", 0, ASSETS_DIR "daemon.elf")) {
    hen_log(ERROR, "[Daemon] The replacement daemon would not start");
    remove(DAEMON_RESTART_MARKER);
    return;
  }

  hen_log(INFO, "[Daemon] Handing over to the replacement daemon");

  _exit(0);
#endif
}

void arm_disc_pass() {
  unlink(DISC_PASS_MARKER);

  if (!config_enabled("disc.close_player") && !config_enabled("disc.eject"))
    return;

  int fd = open(DISC_PASS_MARKER, O_WRONLY | O_CREAT | O_TRUNC, 0666);

  if (fd < 0) {
    hen_log(ERROR, "[Disc] Could not arm the disc pass: %s", strerror(errno));
    return;
  }

  close(fd);
}

bool mount_drives(bool wanted, std::string &message) {
#ifdef __ORBIS__
  message = sync_external_drives(wanted);

  return !message.empty() && message[0] == '{';
#endif

#ifdef __PROSPERO__
  if (!wanted) {
    int released = unmount_drives();

    notify("Released %d drive(s)", released);
    message = "Released " + std::to_string(released) + " drive(s)";

    return true;
  }

  std::string tid = app_tid();

  if (tid == SHELLUI_TID) {
    notify("Will mount drives when an app opens");
    message = "Drives will mount when an app opens";
    return true;
  }

  if (mount_drives_for_app(tid).empty()) {
    notify("Found no drives to mount for %s", tid.c_str());
    message = "No drives to mount for " + tid;
  } else {
    notify("Mounted drives for %s", tid.c_str());
    message = "Mounted drives for " + tid;
  }

  return true;
#endif
}

bool apply_update(const char *path, std::string &message) {
#ifdef __ORBIS__
  if (!config_enabled("services.elfldr")) {
    message = "Enable ELF Loader before updating";
    return false;
  }
#endif

  MappedFile image(path, 0);

  if (!image.data || !elf_valid(image.data, image.size)) {
    message = "The update is not a usable payload";
    return false;
  }

  const release_tag update = image_release(image.data, image.size);
  const release_tag running = running_release();

  if (update.build < 0) {
    message = "That update is not a " NAME " build for " PLATFORM_NAME;
    return false;
  }

  if (compare_release(update, running) <= 0) {
    message = "Already up to date (" + release_text(running) + ")";
    return false;
  }

  hen_log(PASS, "[Update] Accepted %s (%zu bytes), running %s",
          release_text(update).c_str(), image.size,
          release_text(running).c_str());

  if (rename(path, UPDATE_FILE))
    hen_log(WARN,
            "[Update] Could not keep the update as " UPDATE_FILE ": errno=%d",
            errno);

  notify("Starting the update...");

#ifdef __PROSPERO__
  if (!port_open(ELFLDR_PORT)) {
    hen_log(WARN, "[Update] No loader on port %d; starting the update directly",
            (int)ELFLDR_PORT);

    if (spawn_payload(NAME ".elf", image.data, image.size) < 0) {
      message = "The update could not be started";
      return false;
    }

    message = "Update started without the loader";

    return true;
  }
#endif

  if (!relay_elf(image.data, image.size)) {
    message = "The update could not be started";
    return false;
  }

  message = "Update handed to the loader";

  return true;
}

static constexpr const char *ntp_servers[] = {"216.239.35.0", "216.239.35.4"};
static constexpr uint16_t ntp_port = 123;
static constexpr int ntp_wait_ms = 2000;
static constexpr int64_t ntp_unix_offset = 2208988800LL;
static constexpr int64_t earliest_plausible = 1700000000LL;
static constexpr int start_attempts = 6;

static std::mutex clock_mutex;

static bool ask_ntp(const char *server, int64_t &seconds) {
  int fd = socket(AF_INET, SOCK_DGRAM, 0);

  if (fd < 0)
    return false;

  sockaddr_in address{};

  address.sin_family = AF_INET;
  address.sin_port = htons(ntp_port);

  uint8_t packet[48]{};

  packet[0] = 0x1b;

  bool ok = inet_pton(AF_INET, server, &address.sin_addr) == 1 &&
            sendto(fd, packet, sizeof(packet), 0,
                   reinterpret_cast<sockaddr *>(&address),
                   sizeof(address)) == (ssize_t)sizeof(packet);

  pollfd waiting{fd, POLLIN, 0};

  ok = ok && poll(&waiting, 1, ntp_wait_ms) == 1 &&
       recv(fd, packet, sizeof(packet), 0) == (ssize_t)sizeof(packet);

  close(fd);

  if (!ok || (packet[0] & 7) != 4 || !packet[1])
    return false;

  uint32_t stamp = (uint32_t)packet[40] << 24 | (uint32_t)packet[41] << 16 |
                   (uint32_t)packet[42] << 8 | packet[43];

  seconds = (int64_t)stamp - ntp_unix_offset;

  return seconds > earliest_plausible;
}

static bool network_time(int64_t &seconds) {
  for (const char *server : ntp_servers)
    if (ask_ntp(server, seconds))
      return true;

  return false;
}

static bool leave_marker(const std::string &text) {
  static const char staging[] = CLOCK_MARKER ".new";

  return write_asset(staging, reinterpret_cast<const uint8_t *>(text.data()),
                     text.size()) &&
         !rename(staging, CLOCK_MARKER);
}

bool sync_clock(std::string &message) {
  std::lock_guard<std::mutex> guard(clock_mutex);

  if (config_integer("datetime.source", SHELLUI_CLOCK_NETWORK) ==
      (int)SHELLUI_CLOCK_FAKE) {
    message = "Fake date " SHELLUI_CLOCK_FAKE_TEXT " queued";
    return leave_marker("fake\n");
  }

  int64_t seconds = 0;

  if (!network_time(seconds)) {
    message = "The time server did not answer";
    return false;
  }

  message = "Network time " + std::to_string(seconds) + " queued";

  return leave_marker(std::to_string(seconds) + "\n");
}

static void *start_thread(void *) {
  for (int attempt = 0; attempt < start_attempts; attempt++) {
    std::string message;
    bool ok = sync_clock(message);

    if (ok) {
      hen_log(PASS, "[Clock] %s", message.c_str());
      return nullptr;
    }

    hen_log(WARN, "[Clock] Startup update failed: %s", message.c_str());

    sleep(10);
  }

  notify("Could not reach the time server");
  return nullptr;
}

void sync_clock_at_start() {
  unlink(CLOCK_MARKER);

  if (!config_integer("datetime.auto", 0))
    return;

  spawn_thread(start_thread);
}
