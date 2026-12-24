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

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define ELFLDR_PORT 9021

#ifdef __cplusplus

#include <string>
#include <vector>

#include "globals.h"
#include "ipc.h"

struct service_definition {
  int id;
  const char *key, *file;
  uint16_t port;
};

inline constexpr service_definition service_payloads[] = {
    {ELFLDR, "elfldr", "elfldr.elf", ELFLDR_PORT},
#ifdef __ORBIS__
    {BINSRV, "binsrv", "binldr.elf", NEXHEN_PAYLOAD_PORT},
#endif
    {FTPSRV, "ftpsrv", "ftpsrv.elf", 2121},
    {KLOGSRV, "klogsrv", "klogsrv.elf", 3232},
    {WEBSRV, "websrv", "websrv.elf", 8080},
    {SHSRV, "shsrv", "shsrv.elf", 2323},
    {GDBSRV, "gdbsrv", "gdbsrv.elf", 2159},
    {RPCSRV, "rpcsrv", "rpcsrv.elf", RPC_SERVER_PORT},
};

inline const service_definition *service_for(int id) {
  for (const service_definition &service : service_payloads)
    if (service.id == id)
      return &service;

  return nullptr;
}

struct payload_entry {
  std::string name;
  bool autoload;
};

bool entry_auto(const std::vector<payload_entry> &entries,
                const std::string &name);

inline constexpr const char *kPluginEveryTitle = "DEFAULT";

struct plugin_rule {
  std::string title;
  bool autoload;
};

struct plugin_binding {
  std::string path;
  std::vector<plugin_rule> rules;
};

std::vector<plugin_binding> plugin_bindings();

const plugin_binding *plugin_for(const std::vector<plugin_binding> &all,
                                 const std::string &filename);

bool plugin_allows(const plugin_binding *binding, const std::string &tid);

bool plugin_auto(const plugin_binding *binding, const std::string &tid);

std::vector<std::string> plugin_auto_titles(const plugin_binding *binding);

std::string plugin_titles(const plugin_binding *binding);

std::string plugin_auto_text(const plugin_binding *binding);

bool set_plugin_auto(const std::string &filename, const std::string &title,
                     bool enabled, const std::string &path);

void init_plugins_ini();

bool is_elf_header(const uint8_t *data, size_t size = 4);
bool is_self_header(const uint8_t *data, size_t size);
bool read_payload(const char *path, std::vector<uint8_t> &data);
bool relay_elf(const uint8_t *data, size_t size);
struct release_tag {
  std::string version;
  int build = -1;
};

release_tag image_release(const uint8_t *data, size_t size);
release_tag running_release();
int compare_release(const release_tag &left, const release_tag &right);
std::string release_text(const release_tag &tag);
bool revive_daemon();

void init_payload_ini();
std::vector<payload_entry> payload_entries();
bool save_order(const std::vector<std::string> &names);
bool payload_auto(const std::string &name);
bool set_payload_auto(const std::string &name, bool enabled);
std::vector<std::string> sort_payloads(std::vector<std::string> names);

#ifdef __ORBIS__

pid_t spawn_payload(const char *name, const uint8_t *data, size_t size);
bool is_legacy_elf(const uint8_t *data, size_t size);
bool start_elfldr(bool restart = false, bool respawn_daemon = false);
bool relay_bin(const uint8_t *data, size_t size);
void *map_executable(size_t size);

#endif

#ifdef __PROSPERO__

pid_t spawn_payload(const char *name, uint8_t *start, size_t size);
pid_t spawn_payload(char *argv[], uint8_t *start, size_t size);
bool run_payload(const char *name, int port, const char *path,
                 uint8_t *fallback = nullptr, size_t fallback_size = 0);

#endif

#endif
