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

static unsigned payload_lock;
char payload_catalogue[131072];
static char plugin_catalogue[131072];
static char package_catalogue[65536], package_queue[65536];
static char package_request[1024];
static unsigned package_lock, package_pending, package_refresh = 1;
static unsigned package_rescan, package_generation;

unsigned package_catalogue_generation() {
  return __atomic_load_n(&package_generation, __ATOMIC_ACQUIRE);
}

static struct PayloadRequest {
  char name[256];
  unsigned requested, completed;
  bool automatic, enabled, plugin;
  int pid;
} payload_requests[64];

static unsigned catalogue_lock;
static unsigned pending_command = UINT32_MAX;
static char cheat_catalogue[65536];
static unsigned cheat_generation, cheat_refresh = 1, cheat_reload, cheat_poll;

static struct CheatRequest {
  int index;
  unsigned requested, completed;
  bool enabled;
} cheat_requests[16];

static unsigned cheat_lock;

static bool decode_payload_name(const std::string &encoded, char (&name)[256]) {
  if (encoded.empty() || encoded.size() > 510 || encoded.size() % 2)
    return false;

  for (size_t i = 0; i < encoded.size(); i += 2) {
    auto digit = [](char c) {
      return c >= '0' && c <= '9'   ? c - '0'
             : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                    : -1;
    };

    int a = digit(encoded[i]), b = digit(encoded[i + 1]);

    if (a < 0 || b < 0 || !(a * 16 + b) || a * 16 + b == '/')
      return false;

    name[i / 2] = a * 16 + b;
  }

  return true;
}

bool queue_toolbox_action(const std::string &id) {
  if (id == "id_config_fan_reset") {
    unsigned stock = __atomic_load_n(&api->fan_stock, __ATOMIC_ACQUIRE);

    if (stock >= FAN_TARGET_MIN && stock <= FAN_TARGET_MAX)
      queue_integer_setting(SHELLUI_FAN_INDEX, stock);
    else
      hen_log(WARN, "[Fan] Original target is not available yet");

    return true;
  }

  int command = toolbox_command(id);

  if (command < 0)
    return false;

  unsigned empty = UINT32_MAX;

  if (!__atomic_compare_exchange_n(&pending_command, &empty, (unsigned)command,
                                   false, __ATOMIC_RELEASE, __ATOMIC_RELAXED))
    hen_log(WARN, "[Toolbox] %s ignored, an earlier action is still running",
            id.c_str());

  return true;
}

bool pending_payload_value(const char *name, bool automatic, bool &enabled,
                           bool plugin) {
  if (__atomic_exchange_n(&payload_lock, 1, __ATOMIC_ACQUIRE))
    return false;

  bool found = false;

  for (const auto &request : payload_requests)
    if (request.plugin == plugin && request.automatic == automatic &&
        request.requested !=
            __atomic_load_n(&request.completed, __ATOMIC_ACQUIRE) &&
        !strcmp(request.name, name)) {
      enabled = request.enabled;
      found = true;
      break;
    }

  __atomic_store_n(&payload_lock, 0, __ATOMIC_RELEASE);

  return found;
}

static std::string catalogue_copy(const char *source) {
  if (__atomic_exchange_n(&catalogue_lock, 1, __ATOMIC_ACQUIRE))
    return {};

  std::string result(source);

  __atomic_store_n(&catalogue_lock, 0, __ATOMIC_RELEASE);

  return result;
}

std::string payload_catalogue_copy() {
  return catalogue_copy(payload_catalogue);
}

std::string plugin_catalogue_copy() { return catalogue_copy(plugin_catalogue); }

std::string cheat_catalogue_copy() { return catalogue_copy(cheat_catalogue); }

unsigned cheat_catalogue_generation() {
  return __atomic_load_n(&cheat_generation, __ATOMIC_ACQUIRE);
}

bool pending_cheat_value(int index, bool &enabled) {
  if (__atomic_exchange_n(&cheat_lock, 1, __ATOMIC_ACQUIRE))
    return false;

  bool found = false;

  for (const auto &request : cheat_requests)
    if (request.index == index &&
        request.requested !=
            __atomic_load_n(&request.completed, __ATOMIC_ACQUIRE)) {
      enabled = request.enabled;
      found = true;
      break;
    }

  __atomic_store_n(&cheat_lock, 0, __ATOMIC_RELEASE);

  return found;
}

bool queue_cheat_action(const std::string &id, const std::string &value) {
  int index;

  if (!cheat_index(id, index))
    return false;

  if (value != "0" && value != "1")
    return true;

  if (__atomic_exchange_n(&cheat_lock, 1, __ATOMIC_ACQUIRE))
    return true;

  CheatRequest *slot = nullptr;

  for (auto &request : cheat_requests) {
    bool idle = request.requested ==
                __atomic_load_n(&request.completed, __ATOMIC_ACQUIRE);

    if (!idle && request.index == index) {
      slot = &request;
      break;
    }

    if (idle && !slot)
      slot = &request;
  }

  if (slot) {
    slot->index = index;
    slot->enabled = value == "1";
    ++slot->requested;
  }

  __atomic_store_n(&cheat_lock, 0, __ATOMIC_RELEASE);

  return true;
}

bool queue_payload_action(const std::string &id, const std::string &value) {
  const char *launch = kPayloadPrefix, *automatic = kAutoPayloadPrefix;
  const char *plugin_prefix = kPluginPrefix, *rule_prefix = kAutoPluginPrefix;

  bool rule = id.compare(0, strlen(rule_prefix), rule_prefix) == 0;
  bool plugin =
      rule || id.compare(0, strlen(plugin_prefix), plugin_prefix) == 0;
  bool autoload = rule || id.compare(0, strlen(automatic), automatic) == 0;

  if (!plugin && !autoload && id.compare(0, strlen(launch), launch))
    return false;

  char name[256]{};

  if (!decode_payload_name(id.substr(strlen(rule       ? rule_prefix
                                            : plugin   ? plugin_prefix
                                            : autoload ? automatic
                                                       : launch)),
                           name))
    return true;

  if (value != "0" && value != "1")
    return true;

  int pid = plugin && !rule ? plugin_target() : -1;

  if (__atomic_exchange_n(&payload_lock, 1, __ATOMIC_ACQUIRE))
    return true;

  PayloadRequest *slot = nullptr;

  for (auto &request : payload_requests) {
    if (request.plugin == plugin && request.pid == pid &&
        request.automatic == autoload && !strcmp(request.name, name)) {
      slot = &request;
      break;
    }

    if (!slot && request.requested ==
                     __atomic_load_n(&request.completed, __ATOMIC_ACQUIRE))
      slot = &request;
  }

  if (slot) {
    memcpy(slot->name, name, sizeof(name));
    slot->automatic = autoload;
    slot->enabled = value == "1";
    slot->plugin = plugin;
    slot->pid = pid;
    ++slot->requested;
  }

  __atomic_store_n(&payload_lock, 0, __ATOMIC_RELEASE);

  return true;
}

static char payload_order[16385];
static unsigned order_requested, order_completed, order_lock;

static unsigned catalogue_refresh;

void request_storage_refresh() {
  __atomic_store_n(&catalogue_refresh, 1, __ATOMIC_RELEASE);
  __atomic_store_n(&package_rescan, 1, __ATOMIC_RELEASE);
  __atomic_store_n(&package_refresh, 1, __ATOMIC_RELEASE);
}

void request_catalogue_refresh() {
  request_storage_refresh();
  __atomic_store_n(&cheat_reload, 1, __ATOMIC_RELEASE);
}

bool queue_payload_order(const std::vector<std::string> &ids) {
  std::string names;

  for (const auto &id : ids) {
    std::string prefix, key;
    char name[256]{};

    if (!payload_row_key(id, prefix, key) || !decode_payload_name(key, name))
      return false;

    names += name;
    names += '\n';
  }

  if (names.empty() || names.size() >= sizeof(payload_order))
    return false;

  while (__atomic_exchange_n(&order_lock, 1, __ATOMIC_ACQUIRE)) {
  }

  memcpy(payload_order, names.c_str(), names.size() + 1);
  ++order_requested;
  __atomic_store_n(&order_lock, 0, __ATOMIC_RELEASE);

  return true;
}

std::string package_catalogue_copy() {
  return catalogue_copy(package_catalogue);
}

std::string package_queue_copy() { return catalogue_copy(package_queue); }

static bool queue_package_request(const std::string &target, unsigned kind) {
  if (target.empty() || target.size() >= sizeof(package_request))
    return false;

  if (!__atomic_exchange_n(&package_lock, 1, __ATOMIC_ACQUIRE)) {
    if (!package_pending) {
      memcpy(package_request, target.c_str(), target.size() + 1);
      package_pending = kind;
    }

    __atomic_store_n(&package_lock, 0, __ATOMIC_RELEASE);
  }

  return true;
}

bool queue_package_action(const std::string &id) {
  const std::string folder = package_source_root(id);

  if (!folder.empty())
    return queue_package_request(folder, 3);

  std::string path = package_path(id);

  if (path.empty())
    path = queue_target(id);

  return queue_package_request(path, 1);
}

bool queue_package_removal(const std::string &id) {
  return queue_package_request(queue_target(id), 2);
}

static void fetch_cheats() {
  std::string response;

  if (!number_ipc(LIST, LIST_CHEATS, response) ||
      response.size() >= sizeof(cheat_catalogue) ||
      __atomic_exchange_n(&catalogue_lock, 1, __ATOMIC_ACQUIRE))
    return;

  if (strcmp(cheat_catalogue, response.c_str())) {
    memcpy(cheat_catalogue, response.c_str(), response.size() + 1);
    __atomic_add_fetch(&cheat_generation, 1, __ATOMIC_RELEASE);
  }

  __atomic_store_n(&catalogue_lock, 0, __ATOMIC_RELEASE);
}

static bool update_cheats() {
  int index = -1;
  bool enabled = false;
  unsigned sequence = 0, slot = 0;

  if (!__atomic_exchange_n(&cheat_lock, 1, __ATOMIC_ACQUIRE)) {
    for (unsigned i = 0; i < 16 && index < 0; ++i) {
      const auto &request = cheat_requests[i];

      if (request.requested ==
          __atomic_load_n(&request.completed, __ATOMIC_ACQUIRE))
        continue;

      index = request.index;
      enabled = request.enabled;
      sequence = request.requested;
      slot = i;
    }

    __atomic_store_n(&cheat_lock, 0, __ATOMIC_RELEASE);
  }

  if (index >= 0) {
    fetch_cheats();

    bool current = false;
    std::string response;
    bool ok = true;

    if (cheat_catalogue_value(index, current) && current != enabled)
      ok = action_ipc(ACTION_CHEAT_TOGGLE, response, index);

    if (!ok)
      hen_log(FAIL, "[Cheats] %d%s: FAILED %s", index, enabled ? " on" : " off",
              response.c_str());

    fetch_cheats();
    __atomic_store_n(&cheat_requests[slot].completed, sequence,
                     __ATOMIC_RELEASE);

    return true;
  }

  bool due = __atomic_exchange_n(&cheat_refresh, 0, __ATOMIC_ACQ_REL);

  if (__atomic_exchange_n(&cheat_reload, 0, __ATOMIC_ACQ_REL)) {
    std::string response;

    number_ipc(LIST, LIST_CHEATS, response, 1);
    due = true;
  }

  if (cheat_poll && !(--cheat_poll % 20))
    due = true;

  if (due)
    fetch_cheats();

  return false;
}

void update_payloads() {
  char package[1024]{};
  unsigned package_kind = 0;

  if (!__atomic_exchange_n(&package_lock, 1, __ATOMIC_ACQUIRE)) {
    if (package_pending) {
      memcpy(package, package_request, sizeof(package));
      package_kind = package_pending;
    }

    __atomic_store_n(&package_lock, 0, __ATOMIC_RELEASE);
  }

  if (*package) {
    std::string response;
    bool ok = package_kind == 2
                  ? action_ipc(ACTION_PKG_QUEUE_REMOVE, response, -1, package)
                  : payload_ipc(INSTALL_PKG, package, false, false, response);

    if (!ok)
      hen_log(FAIL, "[Package] Request failed: %s", response.c_str());

    while (__atomic_exchange_n(&package_lock, 1, __ATOMIC_ACQUIRE)) {
    }

    package_pending = 0;
    __atomic_store_n(&package_lock, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&package_refresh, 1, __ATOMIC_RELEASE);

    return;
  }

  static unsigned package_ticks;

  if (__atomic_exchange_n(&package_refresh, 0, __ATOMIC_ACQ_REL) ||
      !(package_ticks++ % 100)) {
    bool rescan = __atomic_exchange_n(&package_rescan, 0, __ATOMIC_ACQ_REL);

    for (int32_t kind : {LIST_PKGS, LIST_QUEUE}) {
      std::string response;
      bool ok = number_ipc(LIST, kind, response,
                           kind == LIST_PKGS && rescan ? 1 : -1);

      if (ok && response.size() < sizeof(package_catalogue) &&
          !__atomic_exchange_n(&catalogue_lock, 1, __ATOMIC_ACQUIRE)) {
        const bool changed = kind == LIST_PKGS && response != package_catalogue;
        memcpy(kind == LIST_PKGS ? package_catalogue : package_queue,
               response.c_str(), response.size() + 1);
        __atomic_store_n(&catalogue_lock, 0, __ATOMIC_RELEASE);
        if (changed)
          __atomic_add_fetch(&package_generation, 1, __ATOMIC_RELEASE);
      }
    }
  }

  unsigned queued = __atomic_load_n(&pending_command, __ATOMIC_ACQUIRE);

  if (queued != UINT32_MAX) {
    std::string response;

    const unsigned command = queued & ((1u << kToolboxShift) - 1);
    const int32_t action = queued >> kToolboxShift;
    const bool toolbox_action = command == ACTION;
    const bool cheats = toolbox_action && (action == ACTION_CHEAT_DOWNLOAD ||
                                           action == ACTION_CHEAT_DOWNLOAD_ALL);
    bool ok = toolbox_action
                  ? action_ipc(action, response,
                               cheats ? (int32_t)number_setting(
                                            SHELLUI_NUMBER_CHEAT_SOURCE)
                                      : -1)
                  : payload_ipc(command, nullptr, false, false, response);

    if (cheats) {
      cheat_poll = 600;
      __atomic_store_n(&cheat_refresh, 1, __ATOMIC_RELEASE);
    }

    if (toolbox_action && action == ACTION_PKG_QUEUE_REMOVE)
      __atomic_store_n(&package_refresh, 1, __ATOMIC_RELEASE);

    if (!ok)
      hen_log(FAIL, "[IPC] %u: FAILED %s", command, response.c_str());

    __atomic_store_n(&pending_command, UINT32_MAX, __ATOMIC_RELEASE);

    return;
  }

  std::string order;
  unsigned order_sequence = 0;

  if (!__atomic_exchange_n(&order_lock, 1, __ATOMIC_ACQUIRE)) {
    if (order_requested != order_completed) {
      order = payload_order;
      order_sequence = order_requested;
    }

    __atomic_store_n(&order_lock, 0, __ATOMIC_RELEASE);
  }

  if (!order.empty()) {
    std::string response;
    bool ok = action_ipc(ACTION_PAYLOAD_ORDER, response, -1, order.c_str());

    if (!ok)
      hen_log(FAIL, "[Payload] Load order FAILED %s", response.c_str());

    response.clear();

    if (number_ipc(LIST, LIST_PAYLOADS, response) &&
        !__atomic_exchange_n(&catalogue_lock, 1, __ATOMIC_ACQUIRE)) {
      memcpy(payload_catalogue, response.c_str(), response.size() + 1);
      __atomic_store_n(&catalogue_lock, 0, __ATOMIC_RELEASE);
    }

    while (__atomic_exchange_n(&order_lock, 1, __ATOMIC_ACQUIRE)) {
    }

    order_completed = order_sequence;
    __atomic_store_n(&order_lock, 0, __ATOMIC_RELEASE);

    return;
  }

  if (update_cheats())
    return;

  bool pending = false, automatic = false, enabled = false, plugin = false;
  int pid = -1;
  char name[256]{};
  unsigned sequence = 0, index = 0;

  if (!__atomic_exchange_n(&payload_lock, 1, __ATOMIC_ACQUIRE)) {
    for (unsigned i = 0; i < 64; ++i) {
      auto &request = payload_requests[i];

      if (request.requested ==
          __atomic_load_n(&request.completed, __ATOMIC_ACQUIRE))
        continue;

      pending = true;
      index = i;
      sequence = request.requested;
      memcpy(name, request.name, sizeof(name));
      automatic = request.automatic;
      enabled = request.enabled;
      plugin = request.plugin;
      pid = request.pid;
      break;
    }

    __atomic_store_n(&payload_lock, 0, __ATOMIC_RELEASE);
  }

  std::string response;

  if (pending) {
    bool ok = payload_ipc(plugin ? SET_PLUGIN : SET_PAYLOAD, name, automatic,
                          enabled, response, pid);

    if (!ok)
      hen_log(FAIL, "[Payload] %s: FAILED %s", name, response.c_str());
  }

  static unsigned ticks;
  bool asked = __atomic_exchange_n(&catalogue_refresh, 0, __ATOMIC_ACQ_REL);

  if (!pending && !asked && ticks++ % 100)
    return;

  response.clear();

  if (number_ipc(LIST, LIST_PAYLOADS, response) &&
      !__atomic_exchange_n(&catalogue_lock, 1, __ATOMIC_ACQUIRE)) {
    memcpy(payload_catalogue, response.c_str(), response.size() + 1);
    __atomic_store_n(&catalogue_lock, 0, __ATOMIC_RELEASE);
  }

  response.clear();

  if (number_ipc(LIST, LIST_PLUGINS, response) &&
      !__atomic_exchange_n(&catalogue_lock, 1, __ATOMIC_ACQUIRE)) {
    memcpy(plugin_catalogue, response.c_str(), response.size() + 1);
    __atomic_store_n(&catalogue_lock, 0, __ATOMIC_RELEASE);
  }

  fetch_cheats();

  if (pending) {
    __atomic_store_n(&payload_requests[index].completed, sequence,
                     __ATOMIC_RELEASE);
  }
}

#endif
