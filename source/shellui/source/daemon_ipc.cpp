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

#ifdef __ORBIS__

#include "config.h"
#include "ipc.h"
#include "log.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

#include "core.h"
#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "helpers.h"
#include "nav_patch.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "utilities.h"

int connection(unsigned short port, unsigned timeout_seconds) {
  int fd = api->socket_fn(AF_INET, SOCK_STREAM, 0);

  if (fd < 0)
    return -1;

  struct timeval timeout = {(long)timeout_seconds, 0};
  int yes = 1;

  api->setsockopt_fn(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
  api->setsockopt_fn(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  api->setsockopt_fn(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));

  struct sockaddr_in address = {0};

  address.sin_family = AF_INET;
  address.sin_addr.s_addr = 0x0100007f;
  address.sin_port = (port >> 8) | (port << 8);

  if (api->connect_fn(fd, (struct sockaddr *)&address, sizeof(address))) {
    api->close_fn(fd);
    return -1;
  }

  return fd;
}

bool transfer_setting(int fd, void *data, size_t size, bool sending) {
  auto *bytes = static_cast<char *>(data);

  while (size) {
    ssize_t n = sending
                    ? api->send_fn(fd, bytes, size, 0)
                    : api->recvfrom_fn(fd, bytes, size, 0, nullptr, nullptr);

    if (n <= 0)
      return false;

    bytes += n;
    size -= n;
  }

  return true;
}

static bool ipc_exchange(std::vector<unsigned char> &packet,
                         std::string &response) {
  int fd = connection(LOCAL_PORT, IPC_SERVER_TIMEOUT);
  uint32_t status = ~0u;
  bool ok = fd >= 0 &&
            transfer_setting(fd, packet.data(), packet.size(), true) &&
            transfer_setting(fd, &status, sizeof(status), false);

  if (ok) {
    char buffer[2048];

    for (;;) {
      ssize_t n =
          api->recvfrom_fn(fd, buffer, sizeof(buffer), 0, nullptr, nullptr);

      if (!n)
        break;

      if (n < 0 || response.size() + n >= sizeof(payload_catalogue)) {
        ok = false;
        break;
      }

      response.append(buffer, n);
    }
  }

  if (fd >= 0)
    api->close_fn(fd);

  return ok && !status;
}

static void put_u32(std::vector<unsigned char> &packet, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8)
    packet.push_back(value >> shift);
}

static void put_int(std::vector<unsigned char> &packet, int32_t value) {
  packet.push_back(ARG_INT);
  put_u32(packet, static_cast<uint32_t>(value));
}

static void put_text(std::vector<unsigned char> &packet,
                     const std::string &text) {
  packet.push_back(ARG_STRING);
  put_u32(packet, static_cast<uint32_t>(text.size()));
  packet.insert(packet.end(), text.begin(), text.end());
}

bool number_ipc(unsigned command, int32_t number, std::string &response,
                int flag) {
  std::vector<unsigned char> packet;

  put_u32(packet, command);
  put_int(packet, number);

  if (flag >= 0) {
    packet.push_back(ARG_BOOL);
    packet.push_back(flag);
  }

  return ipc_exchange(packet, response);
}

bool action_ipc(int32_t action, std::string &response, int32_t number,
                const char *text) {
  std::vector<unsigned char> packet;

  put_u32(packet, ACTION);
  put_int(packet, action);

  if (number >= 0)
    put_int(packet, number);

  if (text)
    put_text(packet, text);

  return ipc_exchange(packet, response);
}

bool payload_ipc(unsigned command, const char *name, bool automatic,
                 bool enabled, std::string &response, int pid) {
  std::vector<unsigned char> packet;

  put_u32(packet, command);

  if (name) {
    const bool plugin = command == SET_PLUGIN;
    const char *bar = plugin && automatic ? strchr(name, '|') : 0;

    if (plugin && automatic && !bar)
      return false;

    if (plugin)
      put_int(packet, automatic ? -1 : pid);

    put_text(packet, bar ? bar + 1 : name);

    if (command != INSTALL_PKG) {
      packet.push_back(ARG_BOOL);
      packet.push_back(enabled);
    }

    if (plugin && automatic) {
      put_text(packet, std::string(name, bar - name));
    } else if (automatic) {
      packet.push_back(ARG_BOOL);
      packet.push_back(1);
    }
  }

  return ipc_exchange(packet, response);
}

void notify_rest_prepare() {
  std::string response;

  if (!action_ipc(ACTION_PREPARE_REST, response))
    hen_log(ERROR, "[Rest] The daemon did not answer");
}

#endif
