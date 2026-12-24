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
#include "ipc.h"
#include "log.h"
#include "payload.h"
#include "system.h"
#include "system_includes.h"

#ifdef __PROSPERO__

static bool running(const service_definition &service) {
  return find_proc_by_name(service.file) > 0;
}

static bool launch(const service_definition &service, std::string &) {
  std::string path = std::string(ASSETS_DIR) + service.file;

  return run_payload(service.file, service.port, path.c_str());
}

#endif

#ifdef __ORBIS__

static bool running(const service_definition &service) {
  return service.id == ELFLDR ? port_open(service.port)
                              : find_proc_by_name(service.file) > 0;
}

static bool start_elfldr_process(std::string &message) {
  if (port_open(ELFLDR_PORT) || find_proc_by_name("elfldr.elf") > 0)
    return true;

  bool saved = false;

  set_config_bool("services.elfldr", true, saved);
  message = "elfldr reloading; the daemon restarts with it";
  hen_log(INFO, "[Services] Reloading the ELF loader; the daemon will restart");
  daemon_loader_reload = true;
  daemon_payload_takeover = true;
  daemon_stopping = true;

  return true;
}

static bool launch(const service_definition &service, std::string &message) {
  if (service.id == ELFLDR)
    return start_elfldr_process(message);

  std::string path = std::string(ASSETS_DIR) + service.file;
  MappedFile elf(path, 0);

  if (!elf.data) {
    message = "Cannot read " + path;
    return false;
  }

  return spawn_payload(service.file, elf.data, elf.size) > 0;
}

#endif

static constexpr int service_wait_ticks = 30;
static constexpr int loader_wait_ticks = 100;

static std::string config_key(const service_definition &service) {
  return std::string("services.") + service.key;
}

static bool enabled(const service_definition &service) {
  return config_enabled(config_key(service));
}

static bool wait_until(const service_definition &service, bool up) {
  int ticks = service.id == ELFLDR ? loader_wait_ticks : service_wait_ticks;

  for (int i = 0; i < ticks; i++) {
    if (running(service) == up && (!up || port_open(service.port)))
      return true;

    usleep(100000);
  }

  return false;
}

static bool stop_service(const service_definition &service,
                         std::string &message) {
  pid_t pid;

  for (int round = 0; round < 4 && (pid = find_proc_by_name(service.file)) > 0;
       round++) {
    for (int sig : {SIGTERM, SIGKILL}) {
      if (kill(pid, sig) && errno != ESRCH) {
        message = std::string(service.key) + " could not be stopped";
        return false;
      }

      for (int i = 0; i < 20 && find_proc_by_name(service.file) == pid; i++)
        usleep(100000);

      if (find_proc_by_name(service.file) != pid)
        break;
    }

    if (find_proc_by_name(service.file) == pid) {
      message = std::string(service.key) + " has not exited";
      return false;
    }
  }

  if (running(service)) {
    message = std::string(service.key) + " is still served by another process";
    return false;
  }

  message = std::string(service.key) + " disabled";

  return true;
}

static bool start_service(const service_definition &service,
                          std::string &message) {
  if (running(service)) {
    message = std::string(service.key) + " running on port " +
              std::to_string(service.port);
    return true;
  }

  if (port_open(service.port)) {
    message =
        std::string(service.key) + " port is already in use by another server";
    return false;
  }

  if (!launch(service, message)) {
    if (message.empty())
      message = std::string(service.key) + " failed to start";

    return false;
  }

#ifdef __ORBIS__
  if (service.id == ELFLDR && daemon_loader_reload)
    return true;
#endif

  if (wait_until(service, true)) {
    message = std::string(service.key) + " running on port " +
              std::to_string(service.port);
    return true;
  }

  message = std::string(service.key) + " did not open port " +
            std::to_string(service.port);

  std::string cleanup;

  if (!stop_service(service, cleanup))
    message += "; " + cleanup;

  return false;
}

#ifdef __ORBIS__

static bool answers(const service_definition &service) {
  int fd = connect_local(service.port, 2);

  if (fd < 0)
    return false;

  bool alive = true;

  if (service.id == FTPSRV || service.id == KLOGSRV) {
    char byte;

    alive = recv(fd, &byte, 1, 0) == 1;
  }

  close(fd);

  return alive;
}

bool revive_services() {
  bool healthy = true;

  for (const service_definition &service : service_payloads) {
    if (service.id == ELFLDR || !enabled(service))
      continue;

    if (answers(service))
      continue;

    std::string message;

    hen_log(ERROR, "[Services] %s did not answer after rest; restarting it",
            service.key);

    stop_service(service, message);

    bool started = start_service(service, message);

    hen_log(started ? PASS : FAIL, "[Services] %s", message.c_str());
    healthy &= started;
  }

  return healthy;
}

#endif

int service_for_setting(const std::string &key) {
  for (const service_definition &service : service_payloads)
    if (key == config_key(service))
      return service.id;

  return -1;
}

bool set_service_enabled(int id, bool wanted, std::string &message) {
  const service_definition *service = service_for(id);

  if (!service) {
    message = "No payload is available for this service ID";
    return false;
  }

  bool was_running = running(*service);
  bool ok = wanted ? start_service(*service, message)
                   : stop_service(*service, message);

  if (!ok) {
    hen_log(INFO, "[Services] %s", message.c_str());
    return false;
  }

  bool saved = false;

  if (!set_config_bool(config_key(*service), wanted, saved)) {
    if (was_running != wanted) {
      std::string rollback;
      bool restored = was_running ? start_service(*service, rollback)
                                  : stop_service(*service, rollback);

      hen_log(ERROR, "[Services] Save failed; runtime restoration %s: %s",
              restored ? "complete" : "failed", rollback.c_str());
    }

    message = "Could not save service settings";
    return false;
  }

  return true;
}

void start_services() {
#ifdef __ORBIS__
  if (!init_services()) {
    hen_log(FAIL, "[Services] Cannot initialize config.ini; service settings "
                  "preserved");
    return;
  }

  for (const service_definition &service : service_payloads) {
    if (service.id == ELFLDR || !enabled(service))
      continue;

    std::string message;

    if (!start_service(service, message))
      hen_log(WARN, "[Services] %s", message.c_str());
    else
      hen_log(PASS, "[Services] %s", message.c_str());
  }
#endif
}

#ifdef __ORBIS__

bool ensure_binldr() {
  const service_definition *service = service_for(BINSRV);

  if (running(*service) && port_open(service->port))
    return true;

  std::string message;
  bool started = start_service(*service, message);

  if (!started)
    hen_log(WARN, "[Services] binldr could not start for a BIN payload: %s",
            message.c_str());

  return started;
}

#endif

void apply_elfldr_setting() {
  const service_definition *service = service_for(ELFLDR);
  std::string message;

  if (!enabled(*service)) {
    stop_service(*service, message);
    return;
  }

  if (!start_service(*service, message))
    hen_log(WARN, "[Services] %s", message.c_str());
}
