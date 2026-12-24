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

#include "daemon.h"
#include "globals.h"
#include "log.h"
#include "system.h"
#include "system_includes.h"

#include <dirent.h>
#include <map>

std::string file_extension(const std::string &name) {
  size_t dot = name.rfind('.');

  if (dot == std::string::npos)
    return "";

  std::string extension = name.substr(dot);

  for (char &c : extension)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';

  return extension;
}

#ifdef __ORBIS__
static constexpr const char *payload_extensions[] = {".elf", ".self", ".bin"};
#endif

#ifdef __PROSPERO__
static constexpr const char *payload_extensions[] = {".elf", ".self"};
#endif

bool payload_extension(const std::string &extension) {
  for (const char *allowed : payload_extensions)
    if (extension == allowed)
      return true;

  return false;
}

static constexpr size_t package_limit = 1024;
static constexpr size_t loose_file_limit = 256;
static constexpr size_t package_list_limit = 60000;
static constexpr size_t storage_entry_budget = 400000;
static constexpr int64_t storage_rescan_ms = 1000;

using StorageFiles = std::map<std::string, uint64_t>;

struct StorageCatalogue {
  StorageFiles packages, payloads, plugins;
};

static std::mutex storage_cache_mutex, storage_scan_mutex;
static StorageCatalogue storage_cache;
static std::atomic_bool storage_scan_done{false}, storage_scan_queued{false};

struct StorageWalk {
  StorageCatalogue &found;
  size_t budget;
  int64_t deadline;
  bool complete = true;
  bool cut_short = false;
};

static std::string trimmed_folder(std::string folder) {
  while (folder.size() > 1 && folder.back() == '/')
    folder.pop_back();

  return folder;
}

enum StorageKind { storage_packages, storage_payloads, storage_plugins };

std::vector<std::string> storage_folders(const char *name) {
  std::vector<std::string> folders = {std::string(HEN_DIRECTORY) + name,
                                      std::string(DATA_DIR) + name};

  for (const char *family : {"/mnt/usb", "/mnt/ext"})
    for (int index = 0; index < 8; index++)
      folders.push_back(family + std::to_string(index) + '/' + name);

  return folders;
}

static std::vector<std::string> nested_storage_folders(const char *name) {
  std::vector<std::string> folders = storage_folders(name);
  std::vector<std::string> roots = {trimmed_folder(DATA_DIR)};

  for (const char *family : {"/mnt/usb", "/mnt/ext"})
    for (int index = 0; index < 8; index++)
      roots.push_back(family + std::to_string(index));

  for (const std::string &root : roots) {
    DIR *dir = opendir(root.c_str());

    if (!dir)
      continue;

    while (dirent *entry = readdir(dir)) {
      if (entry->d_name[0] == '.' || entry->d_name[0] == '$' ||
          (entry->d_type != DT_DIR && entry->d_type != DT_UNKNOWN))
        continue;

      const std::string folder = root + '/' + entry->d_name + '/' + name;
      struct stat st {};

      if (std::find(folders.begin(), folders.end(), folder) == folders.end() &&
          !stat(folder.c_str(), &st) && S_ISDIR(st.st_mode))
        folders.push_back(folder);
    }

    closedir(dir);
  }

  return folders;
}

static void walk_storage(const std::string &folder, StorageKind kind,
                         StorageWalk &walk) {
  DIR *dir = opendir(folder.c_str());

  if (!dir)
    return;

  while (walk.complete) {
    dirent *entry = readdir(dir);

    if (!entry)
      break;

    const char *name = entry->d_name;

    if (name[0] == '.' || name[0] == '$')
      continue;

    if (!walk.budget || (!(--walk.budget & 63) && walk.deadline &&
                         uptime_ms() >= walk.deadline)) {
      walk.complete = false;
      walk.cut_short = true;
      break;
    }

    const std::string path = folder + '/' + name;
    struct stat st {};
    unsigned char type = entry->d_type;

    if (type == DT_UNKNOWN) {
      if (lstat(path.c_str(), &st))
        continue;

      type = S_ISREG(st.st_mode) ? DT_REG : 0;
    }

    if (type != DT_REG)
      continue;

    const std::string extension = file_extension(name);
    StorageFiles *files = nullptr;
    size_t limit = loose_file_limit;

    if (kind == storage_packages) {
      if (extension == ".pkg") {
        files = &walk.found.packages;
        limit = package_limit;
      }
    } else if (kind == storage_plugins) {
      if (extension == ".prx" || extension == ".sprx" || extension == ".elf" ||
          extension == ".self")
        files = &walk.found.plugins;
    } else if (payload_extension(extension) && strcasecmp(name, "eboot.bin")) {
      files = &walk.found.payloads;
    }

    if (!files || files->size() >= limit)
      continue;

    if (!st.st_mode && lstat(path.c_str(), &st))
      continue;

    (*files)[path] = (uint64_t)st.st_size;
    walk.complete = walk.found.packages.size() < package_limit;
  }

  closedir(dir);
}

#ifdef __PROSPERO__

static void walk_payload_manager(StorageWalk &walk) {
  for (const char *kind : {"repo", "local"}) {
    const std::string root = std::string(PAYLOAD_MANAGER_DIR) + kind + '/';
    std::vector<std::string> slots;

    if (!list_dir(root, slots))
      continue;

    for (const std::string &slot : slots)
      if (!slot.empty() && slot[0] != '.')
        walk_storage(root + slot, storage_payloads, walk);
  }
}

#endif

static size_t drop_missing(StorageFiles &files) {
  size_t dropped = 0;

  for (auto file = files.begin(); file != files.end();) {
    struct stat st {};

    if (lstat(file->first.c_str(), &st) || !S_ISREG(st.st_mode)) {
      file = files.erase(file);
      dropped++;
    } else {
      file->second = (uint64_t)st.st_size;
      ++file;
    }
  }

  return dropped;
}

void rescan_storage(bool limited) {
  std::unique_lock<std::mutex> scanning(storage_scan_mutex, std::defer_lock);

  if (!limited)
    scanning.lock();
  else if (!scanning.try_lock())
    return;

  StorageCatalogue found;

  {
    std::lock_guard<std::mutex> guard(storage_cache_mutex);

    found = storage_cache;
  }

  const size_t dropped = drop_missing(found.packages) +
                         drop_missing(found.payloads) +
                         drop_missing(found.plugins);

  StorageWalk walk{found, storage_entry_budget,
                   limited ? uptime_ms() + storage_rescan_ms : 0};

  for (const std::string &folder : storage_folders("pkgs"))
    walk_storage(folder, storage_packages, walk);

  for (const char *family : {"/mnt/usb", "/mnt/ext"})
    for (int index = 0; index < 8; index++)
      walk_storage(family + std::to_string(index), storage_packages, walk);

  for (const std::string &folder : nested_storage_folders("payloads"))
    walk_storage(folder, storage_payloads, walk);

#ifdef __PROSPERO__
  walk_payload_manager(walk);
#endif

  for (const std::string &folder : nested_storage_folders("plugins"))
    walk_storage(folder, storage_plugins, walk);

  bool changed = dropped || !walk.complete;

  {
    std::lock_guard<std::mutex> guard(storage_cache_mutex);

    changed = changed || !storage_scan_done ||
              found.packages.size() != storage_cache.packages.size() ||
              found.payloads.size() != storage_cache.payloads.size() ||
              found.plugins.size() != storage_cache.plugins.size();

    std::swap(storage_cache, found);
  }

  if (changed)
    hen_log(INFO,
            "[Storage] Found %u package(s), %u payload(s) and %u plugin(s); %u "
            "gone since the last scan%s",
            (unsigned)storage_cache.packages.size(),
            (unsigned)storage_cache.payloads.size(),
            (unsigned)storage_cache.plugins.size(), (unsigned)dropped,
            walk.complete ? "" : "; the scan stopped early");

  storage_scan_done = true;
  scanning.unlock();

  if (limited && walk.cut_short)
    start_storage_scan();
}

static void *storage_scan_thread(void *) {
  rescan_storage(false);
  storage_scan_queued = false;

  return nullptr;
}

void start_storage_scan() {
  if (storage_scan_queued.exchange(true))
    return;

  pthread_t thread;

  if (pthread_create(&thread, nullptr, storage_scan_thread, nullptr)) {
    hen_log(ERROR, "[Storage] The scan thread could not be started");
    storage_scan_queued = false;
    storage_scan_done = true;
    return;
  }

  pthread_detach(thread);
}

void await_storage_scan() {
  for (int i = 0; i < 60 && !storage_scan_done; i++)
    usleep(50000);
}

static std::vector<std::string>
found_files(StorageFiles StorageCatalogue::*kind) {
  std::vector<std::string> paths;
  std::lock_guard<std::mutex> guard(storage_cache_mutex);

  for (const auto &file : storage_cache.*kind)
    paths.push_back(file.first);

  return paths;
}

std::vector<std::string> found_payloads() {
  return found_files(&StorageCatalogue::payloads);
}

std::vector<std::string> found_plugins() {
  return found_files(&StorageCatalogue::plugins);
}

std::string find_packages() {
  await_storage_scan();

  StorageCatalogue live;

  {
    std::lock_guard<std::mutex> guard(storage_cache_mutex);

    live.packages = storage_cache.packages;
  }

  StorageFiles &files = live.packages;
  const std::string own = trimmed_folder(PKGS_DIR);
  const std::string inside = own + '/';

  for (auto file = files.lower_bound(inside);
       file != files.end() && file->first.starts_with(inside);)
    file = files.erase(file);

  StorageWalk walk{live, storage_entry_budget, 0};

  walk_storage(own, storage_packages, walk);

  std::string result;

  for (const auto &[path, size] : files) {
    const std::string line = path + '\t' + std::to_string(size) + '\n';

    if (result.size() + line.size() > package_list_limit)
      break;

    result += line;
  }

  errno = 0;

  return result;
}

static constexpr uint32_t pkg_magic = 0x7f434e54;
static constexpr uint32_t pkg_sfo_entry = 0x1000;
static constexpr size_t pkg_entry_size = 32;
static constexpr size_t pkg_entry_limit = 8192;
static constexpr size_t pkg_sfo_limit = 4 * 1024 * 1024;
static constexpr size_t pkg_reply_limit = 60000;
static constexpr size_t pkg_cache_limit = 2048;

static std::mutex pkg_info_mutex;
static std::map<std::string, std::string> pkg_info_cache;

static uint32_t big32(const uint8_t *bytes) {
  return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 |
         (uint32_t)bytes[2] << 8 | bytes[3];
}

static bool read_at(int fd, void *out, size_t size, off_t offset) {
  return pread(fd, out, size, offset) == (ssize_t)size;
}

static std::string package_sfo(int fd) {
  uint8_t header[0x20];

  if (!read_at(fd, header, sizeof(header), 0) || big32(header) != pkg_magic)
    return "";

  uint32_t count = big32(header + 0x10);
  uint32_t table = big32(header + 0x18);

  if (!count || count > pkg_entry_limit)
    return "";

  std::vector<uint8_t> entries(count * pkg_entry_size);

  if (!read_at(fd, entries.data(), entries.size(), table))
    return "";

  for (uint32_t i = 0; i < count; i++) {
    const uint8_t *entry = entries.data() + i * pkg_entry_size;

    if (big32(entry) != pkg_sfo_entry)
      continue;

    uint32_t offset = big32(entry + 0x10);
    uint32_t size = big32(entry + 0x14);

    if (!size || size > pkg_sfo_limit)
      return "";

    std::string sfo(size, '\0');

    return read_at(fd, sfo.data(), size, offset) ? sfo : "";
  }

  return "";
}

static std::string printable(std::string text) {
  for (char &c : text)
    if ((unsigned char)c < 0x20)
      c = ' ';

  while (!text.empty() && text.back() == ' ')
    text.pop_back();

  return text;
}

std::string read_package_sfo(const std::string &path) {
  int fd = open(path.c_str(), O_RDONLY);

  if (fd < 0)
    return "";

  std::string sfo = package_sfo(fd);

  close(fd);

  return sfo;
}

static std::string read_package_info(const std::string &path) {
  std::string sfo = read_package_sfo(path);

  if (sfo.empty()) {
    hen_log(WARN, "[Storage] No readable param.sfo in %s", path.c_str());
    return "\t\t";
  }

  std::string version =
      sfo_text(sfo, sfo_text(sfo, "CATEGORY") == "ac" ? "VERSION" : "APP_VER");

  return printable(sfo_text(sfo, "TITLE_ID")) + '\t' + printable(version) +
         '\t' + printable(sfo_text(sfo, "TITLE"));
}

static std::string package_info(const std::string &line) {
  std::lock_guard<std::mutex> guard(pkg_info_mutex);

  auto found = pkg_info_cache.find(line);

  if (found != pkg_info_cache.end())
    return found->second;

  if (pkg_info_cache.size() >= pkg_cache_limit)
    pkg_info_cache.clear();

  std::string info = read_package_info(line.substr(0, line.find('\t')));

  pkg_info_cache[line] = info;

  return info;
}

std::string describe_packages(const std::string &list) {
  std::string described;

  for (size_t pos = 0; pos < list.size();) {
    size_t end = list.find('\n', pos);

    if (end == std::string::npos)
      end = list.size();

    std::string line = list.substr(pos, end - pos);

    pos = end + 1;

    if (line.empty())
      continue;

    described += line + '\t' + package_info(line) + '\n';
  }

  return described.size() <= pkg_reply_limit ? described : list;
}
