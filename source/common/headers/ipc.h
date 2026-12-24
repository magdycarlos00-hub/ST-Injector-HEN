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

#pragma once

#include <arpa/inet.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <variant>
#include <vector>

constexpr uint16_t PORT = 9028;
constexpr uint16_t LOCAL_PORT = 9030;

enum ipc_command : uint32_t {
  UNJAIL_APP = 0xDEADBEEF,
  REJAIL_APP = 0xBEEEEEEF,

  ACTION = 0,
  EXIT_APP = 1,
  INSTALL_PKG = 2,
  SET_SETTING = 3,
  SET_PAYLOAD = 4,
  SET_PLUGIN = 5,
  LIST = 6
};

enum list_kind : int32_t {
  LIST_PAYLOADS,
  LIST_PLUGINS,
  LIST_PKGS,
  LIST_QUEUE,
  LIST_CHEATS,
  LIST_VERSIONS
};

enum action_kind : int32_t {
  ACTION_RESTART_SHELLUI,
  ACTION_RESTART_DAEMON,
  ACTION_UPDATE,
  ACTION_SYNC_CLOCK,
  ACTION_PREPARE_REST,
  ACTION_CHEAT_TOGGLE,
  ACTION_CHEAT_DOWNLOAD,
  ACTION_CHEAT_DOWNLOAD_ALL,
  ACTION_LAUNCH_PAYLOAD,
  ACTION_PAYLOAD_ORDER,
  ACTION_PKG_QUEUE_REMOVE,
  ACTION_STORAGE_INFO,
  ACTION_CLEANUP_STORAGE,
  ACTION_BACKUP_APP_DB,
  ACTION_REVIVE_SERVICES
};

enum ipc_status : uint32_t {
  IPC_OK = 0,
  IPC_ERROR = 1,
  IPC_NOT_IMPLEMENTED = 2
};

enum service_id : int {
  ELFLDR,
  FTPSRV = 2,
  KLOGSRV,
  WEBSRV,
  SHSRV,
  GDBSRV,
  BINSRV,
  RPCSRV
};

enum ArgType : uint8_t {
  ARG_INT = 0,
  ARG_FLOAT = 1,
  ARG_BOOL = 2,
  ARG_STRING = 3
};

using ArgValue = std::variant<int32_t, float, bool, std::string, const char *>;

inline std::vector<uint8_t> serialize_arg(const ArgValue &val) {
  std::vector<uint8_t> buf;

  if (std::holds_alternative<int32_t>(val)) {
    buf.push_back(ARG_INT);

    uint32_t v = htonl(static_cast<uint32_t>(std::get<int32_t>(val)));
    uint8_t v_bytes[4];

    memcpy(v_bytes, &v, 4);
    buf.insert(buf.end(), v_bytes, v_bytes + 4);
  } else if (std::holds_alternative<float>(val)) {
    buf.push_back(ARG_FLOAT);

    float f = std::get<float>(val);
    uint32_t tmp;

    memcpy(&tmp, &f, sizeof(f));
    tmp = htonl(tmp);

    uint8_t f_bytes[4];

    memcpy(f_bytes, &tmp, 4);
    buf.insert(buf.end(), f_bytes, f_bytes + 4);
  } else if (std::holds_alternative<bool>(val)) {
    buf.push_back(ARG_BOOL);
    buf.push_back(std::get<bool>(val) ? 1 : 0);
  } else if (std::holds_alternative<std::string>(val)) {
    buf.push_back(ARG_STRING);

    const std::string &s = std::get<std::string>(val);
    uint32_t len = htonl(static_cast<uint32_t>(s.size()));
    uint8_t len_bytes[4];

    memcpy(len_bytes, &len, 4);
    buf.insert(buf.end(), len_bytes, len_bytes + 4);
    buf.insert(buf.end(), s.begin(), s.end());
  } else if (std::holds_alternative<const char *>(val)) {
    buf.push_back(ARG_STRING);

    const char *s = std::get<const char *>(val);

    uint32_t raw_len = (s != nullptr) ? static_cast<uint32_t>(strlen(s)) : 0;
    uint32_t len = htonl(raw_len);

    uint8_t len_bytes[4];

    memcpy(len_bytes, &len, 4);
    buf.insert(buf.end(), len_bytes, len_bytes + 4);

    if (s != nullptr && raw_len > 0) {
      buf.insert(buf.end(), s, s + raw_len);
    }
  }

  return buf;
}

#define IPC_SERVER_TIMEOUT 15
#define IPC_REVIVE_WAIT 10

extern bool ipc_auto_revive;

bool ipc_send(uint32_t cmd, const std::vector<ArgValue> &args,
              std::string *response = nullptr);
