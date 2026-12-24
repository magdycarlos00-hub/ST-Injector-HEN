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

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <sys/types.h>
#include <vector>

#include "mounts.h"
#include "nineS.hpp"
#include "pkg.h"

#define UPDATE_URL                                                             \
  "https://github.com/magdycarlos00-hub/ST-Injector-HEN/releases/latest/"      \
  "download/" NAME "-" PLATFORM_NAME ".elf"

struct IpcListeners {
  int network = -1;
  int local = -1;
};

bool ipc_listen(IpcListeners &listeners);
void ipc_close(IpcListeners &listeners);
void ipc_serve(const IpcListeners &listeners);

bool spawn_thread(void *(*entry)(void *));
bool daemon_should_stop();
void daemon_idle();
void start_zombie_reaper();

void prepare_for_rest(const char *why);
bool rest_pending();
bool rest_active();
void start_rest_watch();

#ifdef __PROSPERO__
extern std::atomic_bool shellui_restart_requested;

void start_etahen_ipc();
bool decrypt_game_selfs(const std::string &target, int &decrypted, int &failed);
#endif

bool restart_allowed(bool daemon, std::string &message);
void restart_now(bool daemon);

bool mount_drives(bool wanted, std::string &message);

void arm_disc_pass();
bool sync_clock(std::string &message);
void sync_clock_at_start();

#ifdef __ORBIS__
bool revive_services();
#endif

void start_services();
int service_for_setting(const std::string &key);
bool set_service_enabled(int id, bool enabled, std::string &message);
void apply_elfldr_setting();

std::string list_payloads();
bool set_payload_autoload(const std::string &name, bool enabled);
bool set_payload_order(const std::string &names);
void autoload_payloads();

bool set_payload_running(const std::string &name, int wanted,
                         std::string &message);
bool launch_payload(const std::string &name, const std::string &path,
                    std::string &message);

std::string read_package_sfo(const std::string &path);

uint8_t *mc4_decrypt(const uint8_t *data, size_t size, size_t *out_size);
void sha256_digest(const uint8_t *data, size_t size, uint8_t digest[32]);
std::string sha256_hex(const uint8_t *data, size_t size);

int reap_zombies();
void unjail_app(pid_t override_pid = -1, bool announce = true);
void rejail_app(pid_t override_pid = -1, bool announce = true);
bool app_is_unjailed(pid_t pid);

std::string file_extension(const std::string &name);
bool payload_extension(const std::string &extension);
std::string find_packages();
std::vector<std::string> storage_folders(const char *name);
std::vector<std::string> found_payloads();
std::vector<std::string> found_plugins();
void rescan_storage(bool limited = true);
void start_storage_scan();
void await_storage_scan();
std::string describe_packages(const std::string &list);

std::string list_plugins();
bool set_plugin(pid_t pid, const std::string &path, bool enabled,
                std::string &message);
bool set_plugin_rule(const std::string &name, const std::string &title,
                     bool enabled, std::string &message);
void log_plugin_call(const char *action, const std::string &path, pid_t pid,
                     const PluginCall &call);
void make_plugin_executable(const std::string &path);
void start_early_load_watch();
pid_t held_game_pid();

#ifdef __ORBIS__
void autoload_plugins();
#endif

void update_fan_control();
bool set_fan_target(unsigned target, std::string &error);
bool read_fan_settings(unsigned &target, unsigned &stock, std::string &error);

struct StorageReport {
  uint64_t user_total = 0;
  uint64_t user_free = 0;
  uint64_t data_total = 0;
  uint64_t data_free = 0;
  uint64_t tmp_bytes = 0;
  size_t tmp_files = 0;
  size_t log_files = 0;
  bool has_db_backup = false;
  uint64_t db_backup_size = 0;
};

StorageReport collect_storage_report();
bool cleanup_storage(std::string &summary, uint64_t *freed_bytes = nullptr,
                     size_t *removed_count = nullptr);
bool backup_app_db(std::string &summary);
bool tools_revive_services(std::string &summary);
std::string tools_storage_summary();

void warm_cheats(const std::string &tid);
int reload_cheats();
std::string cheat_list_status();
std::string title_versions();
bool toggle_cheat(size_t index);
bool download_cheats(int source, const std::string &title_id = "",
                     bool everything = false);

struct MappedFile {
  uint8_t *data = nullptr;
  size_t size = 0;

  MappedFile(const std::string &path, int flags);
  MappedFile(const MappedFile &) = delete;
  MappedFile &operator=(const MappedFile &) = delete;
  ~MappedFile();
};

class Downloader {
public:
  Downloader() = default;
  ~Downloader() = default;

  Downloader(const Downloader &) = delete;
  Downloader &operator=(const Downloader &) = delete;

  bool fetch(const char *url, const char *path, bool quiet = true);
  bool fetch_text(const char *url, std::string &text, size_t limit = 0);
};

bool start_update(const std::string &url, std::string &message);
void start_update_check();
bool apply_update(const char *path, std::string &message);

#ifdef __ORBIS__

extern std::atomic_bool daemon_stopping;
extern std::atomic_bool shellui_restarting;
extern std::atomic_bool shellui_online;
extern std::atomic_bool daemon_relaunch;
extern std::atomic_bool daemon_payload_takeover;
extern std::atomic_bool daemon_loader_reload;

bool ensure_binldr();
void run_pending_autoload();

void update_fps(unsigned options);
void stop_fps();

#endif

bool headset_loaded(pid_t pid);
bool headset_open(pid_t pid);
void *headset_thread(void *);
