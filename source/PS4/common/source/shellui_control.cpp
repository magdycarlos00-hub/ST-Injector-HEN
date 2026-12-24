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

#include <errno.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>

#include "config.h"
#include "globals.h"
#include "log.h"
#include "process.h"
#include "shellui.h"

static uintptr_t shellui_command(uint32_t command) {
  int fd = socket(AF_INET, SOCK_DGRAM, 0);

  if (fd < 0)
    return 0;

  struct timeval timeout {
    8, 0
  };

  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

  sockaddr_in address{};

  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = htons(SHELLUI_GUARD_PORT);

  uintptr_t context = 0;

  if (!connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) &&
      send(fd, &command, sizeof(command), 0) == sizeof(command)) {
    if (recv(fd, &context, sizeof(context), 0) != sizeof(context))
      context = 0;
  }

  close(fd);

  return context;
}

static int shellui_probe() {
  int fd = socket(AF_INET, SOCK_DGRAM, 0);

  if (fd < 0)
    return -1;

  sockaddr_in address{};

  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = htons(SHELLUI_GUARD_PORT);

  int result =
      bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address));
  int saved = errno;

  close(fd);

  if (!result)
    return 0;

  return saved == EADDRINUSE ? 1 : -1;
}

bool shellui_active() { return shellui_probe() == 1; }

bool stop_shellui() {
  const int state = shellui_probe();

  if (state <= 0)
    return true;

  pid_t pid = find_proc_by_name("SceShellUI");
  uintptr_t context = shellui_command(SHELLUI_STOP_MAGIC);

  if (pid <= 0 || !context) {
    hen_log(
        ERROR,
        "[Boot] ShellUI worker did not acknowledge shutdown; reload aborted");
    hen_log(INFO, "[Boot] The old ShellUI worker needs a one-time reboot");
    return false;
  }

  if (worker_stop(pid, context)) {
    LOG_PERROR("ShellUI worker cleanup");
    return false;
  }

  return true;
}

bool wait_shellui(pid_t daemon) {
  if (!config_enabled("debug.inject_shellui"))
    return true;

  for (int i = 0; i < 100; ++i) {
    if (shellui_command(SHELLUI_STATUS_MAGIC))
      return true;

    if (daemon > 0 && get_process(daemon).process_id <= 0) {
      hen_log(INFO, "[Boot] The daemon exited before ShellUI acknowledged it");

      return false;
    }

    usleep(200000);
  }

  return false;
}

bool adopt_shellui() {
  pid_t pid = find_proc_by_name("SceShellUI");
  uintptr_t context = shellui_command(SHELLUI_STATUS_MAGIC);

  return pid > 0 && context && !worker_adopt(pid, context);
}

bool inject_shellui(uint8_t *data, size_t size) {
  pid_t pid = find_proc_by_name("SceShellUI");

  return pid > 0 && worker_start(pid, data, size) == 0;
}
