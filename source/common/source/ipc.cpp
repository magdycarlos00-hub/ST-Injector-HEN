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

#include "ipc.h"
#include "log.h"
#include "payload.h"
#include "system.h"
#include "system_includes.h"

bool ipc_auto_revive = false;

static bool try_ipc_command(uint32_t command, const std::vector<ArgValue> &args,
                            std::string *response) {
  int sock = connect_local(LOCAL_PORT, 5);

  if (sock < 0)
    return false;

  uint32_t wire_command = htonl(command);
  bool ok = send_all(sock, &wire_command, sizeof(wire_command));

  for (const auto &argument : args) {
    if (!ok)
      break;

    auto bytes = serialize_arg(argument);

    ok = send_all(sock, bytes.data(), bytes.size());
  }

  if (ok)
    shutdown(sock, SHUT_WR);

  uint32_t wire_status = 0;

  for (size_t got = 0; ok && got < sizeof(wire_status);) {
    ssize_t count =
        recv(sock, (char *)&wire_status + got, sizeof(wire_status) - got, 0);

    if (count < 0 && errno == EINTR)
      continue;

    if (count <= 0)
      ok = false;
    else
      got += count;
  }

  if (response)
    response->clear();

  char buffer[4096];
  size_t total = 0;

  while (ok) {
    ssize_t count = recv(sock, buffer, sizeof(buffer), 0);

    if (count < 0 && errno == EINTR)
      continue;

    if (count < 0) {
      ok = false;
      break;
    }

    if (!count)
      break;

    total += count;

    if (total > 65536) {
      ok = false;
      break;
    }

    if (response)
      response->append(buffer, count);
  }

  close(sock);

  if (!ok) {
    hen_log(ERROR, "[IPC] Command 0x%X did not complete", command);
    return false;
  }

  uint32_t status = ntohl(wire_status);

  if (status != IPC_OK)
    hen_log(INFO, "[IPC] Command 0x%X returned status %u", command, status);

  return status == IPC_OK;
}

bool ipc_send(uint32_t command, const std::vector<ArgValue> &args,
              std::string *response) {
  if (try_ipc_command(command, args, response))
    return true;

  if (!ipc_auto_revive || port_open(LOCAL_PORT))
    return false;

  if (!revive_daemon())
    return false;

  for (int i = 0; i < IPC_REVIVE_WAIT && !port_open(LOCAL_PORT); ++i)
    sleep(1);

  hen_log(WARN, "[IPC] Retrying command 0x%X", command);

  return try_ipc_command(command, args, response);
}
