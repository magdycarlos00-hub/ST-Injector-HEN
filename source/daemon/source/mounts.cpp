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

#ifdef __ORBIS__
#include "json.h"

using json = nlohmann::json;
#endif

#include "config.h"
#include "globals.h"
#include "log.h"
#include "process.h"
#include "system.h"
#include "system_includes.h"

#include <dirent.h>
#include <sys/mount.h>
#include <sys/uio.h>

static bool dir_has_entries(const char *path) {
  std::vector<std::string> names;

  return list_dir(path, names) && !names.empty();
}

static bool mounted_at(const std::string &path) {
  std::string key = path;
  struct statfs fs {};

  while (key.size() > 1 && key.back() == '/')
    key.pop_back();

  return !statfs(key.c_str(), &fs) && key == fs.f_mntonname;
}

static bool external_drive(const std::string &path) {
  for (const char *source : external_mount_sources)
    if (path == source)
      return true;

  return false;
}

#ifdef __ORBIS__

static constexpr const char *mount_journal = SYS_TMP "nexhen-mounts.json";
static std::mutex mount_mutex;
static bool external_settled = false;

static bool sandbox_name(const std::string &name) {
  return name.size() == 13 && valid_title_id(name.substr(0, 9)) &&
         name[9] == '_' && name[10] >= '0' && name[10] <= '9' &&
         name[11] >= '0' && name[11] <= '9' && name[12] >= '0' &&
         name[12] <= '9';
}

static bool mount_target(const std::string &source, const std::string &target) {
  const std::string prefix = SANDBOX_DIR;

  if (!external_drive(source) || !target.starts_with(prefix))
    return false;

  const std::string rest = target.substr(prefix.size());
  const auto slash = rest.find('/');

  return slash != std::string::npos && sandbox_name(rest.substr(0, slash)) &&
         rest.substr(slash + 1) == "mnt/" + base_name(source);
}

static bool real_directory(const std::string &path) {
  struct stat st {};

  return !lstat(path.c_str(), &st) && S_ISDIR(st.st_mode);
}

static bool owned_mount(const json &entry, const struct statfs &fs) {
  return !strcmp(fs.f_fstypename, "nullfs") &&
         entry["source"] == fs.f_mntfromname &&
         entry["target"] == fs.f_mntonname &&
         entry["fsid0"] == fs.f_fsid.val[0] &&
         entry["fsid1"] == fs.f_fsid.val[1];
}

static bool load_mounts(json &records) {
  records = json::array();

  int fd = open(mount_journal, O_RDONLY | O_NOFOLLOW);

  if (fd < 0)
    return errno == ENOENT;

  char text[32769];
  ssize_t count = read(fd, text, sizeof(text));

  close(fd);

  if (count <= 0 || count >= (ssize_t)sizeof(text))
    return false;

  records = json::parse(text, text + count, nullptr, false);

  if (!records.is_array() || records.size() > 100)
    return false;

  for (const auto &entry : records) {
    if (!entry.is_object() || !entry.contains("source") ||
        !entry.contains("target") || !entry["source"].is_string() ||
        !entry["target"].is_string() || !entry.contains("fsid0") ||
        !entry.contains("fsid1") || !entry["fsid0"].is_number_integer() ||
        !entry["fsid1"].is_number_integer() ||
        !mount_target(entry["source"], entry["target"]))
      return false;
  }

  return true;
}

static bool save_mounts(const json &records) {
  if (records.empty())
    return !unlink(mount_journal) || errno == ENOENT;

  const auto text = records.dump();

  return write_asset(mount_journal, (const uint8_t *)text.data(), text.size());
}

static std::vector<std::string> waiting;

std::string sync_external_drives(bool enabled) {
  std::lock_guard<std::mutex> guard(mount_mutex);
  static process_info candidate;
  static time_t since = 0;
  json records;

  if (!load_mounts(records))
    return "Cannot read mount ownership journal";

  external_settled = !enabled && records.empty();

  if (external_settled) {
    candidate = {};
    since = 0;
    return json({{"enabled", false},
                 {"mounted", 0},
                 {"pending_release", 0},
                 {"title_id", ""}})
        .dump();
  }

  struct statfs *mounts = nullptr;
  int count = getmntinfo(&mounts, MNT_NOWAIT);

  if (count <= 0)
    return "Cannot read mounted filesystems";

  std::vector<struct statfs> snapshot(mounts, mounts + count);

  auto exact_mount = [&](const std::string &path) -> const struct statfs * {
    for (const auto &fs : snapshot)
      if (path == fs.f_mntonname)
        return &fs;

    return nullptr;
  };

  auto app = enabled ? front_app() : process_info{};
  bool running = app.process_id > 0;

  bool ready = running && (app.state == SRUN || app.state == SSLEEP) &&
               !(app.flags & (P_PPWAIT | P_INEXEC | P_WEXIT | P_WKILLED |
                              P_TRACED | P_STOPPED));

  struct timespec now {};

  clock_gettime(CLOCK_MONOTONIC, &now);

  if (!ready || !same_instance(app, candidate) || app.name != candidate.name) {
    candidate = app;
    since = now.tv_sec;
  }

  ready = ready && now.tv_sec - since >= 5;

  std::string keep_prefix =
      running ? std::string(SANDBOX_DIR) + app.tid + "_" : "";
  json kept = json::array();
  bool changed = false;
  int busy = 0;

  for (const auto &entry : records) {
    std::string target = entry["target"];
    const auto *fs = exact_mount(target);

    if (!fs || !owned_mount(entry, *fs)) {
      changed = true;
      continue;
    }

    const std::string folder = target.substr(0, target.find_last_of('/'));
    const std::string sandbox = folder.substr(0, folder.find_last_of('/'));
    const bool connected = exact_mount(entry["source"]) != nullptr;

    if (!keep_prefix.empty() && target.starts_with(keep_prefix) &&
        real_directory(sandbox + "/app0")) {
      if (connected)
        std::erase(waiting, target);
      else if (std::find(waiting.begin(), waiting.end(), target) ==
               waiting.end()) {
        waiting.push_back(target);
        hen_log(INFO,
                "[Mounts] %s was disconnected; %s stays until the game "
                "closes",
                entry["source"].get<std::string>().c_str(), target.c_str());
      }

      kept.push_back(entry);
      continue;
    }

    if (unmount(target.c_str(), connected ? 0 : MNT_FORCE)) {
      kept.push_back(entry);
      ++busy;
    } else {
      hen_log(INFO, "[Mounts] Released %s", target.c_str());
      std::erase(waiting, target);
      rmdir(target.c_str());
      rmdir(folder.c_str());
      changed = true;
    }
  }

  records = std::move(kept);

  if (changed && !save_mounts(records))
    return "Cannot save mount ownership journal";

  bool complete = true;

  if (ready) {
    std::vector<std::string> names;

    if (!list_dir(SANDBOX_DIR, names))
      return "Cannot read application sandboxes";

    std::vector<std::string> targets;

    for (const std::string &name : names) {
      if (!sandbox_name(name) || name.compare(0, 9, app.tid))
        continue;

      std::string sandbox = std::string(SANDBOX_DIR) + name;

      if (!real_directory(sandbox) || !real_directory(sandbox + "/app0"))
        continue;

      targets.push_back(sandbox);
    }

    for (const auto &sandbox : targets) {
      for (const char *source : external_mount_sources) {
        if (!exact_mount(source) || !real_directory(source))
          continue;

        const std::string folder = sandbox + "/mnt";
        const std::string target = folder + '/' + base_name(source);

        if (exact_mount(target) || mounted_at(target) ||
            dir_has_entries(target.c_str()))
          continue;

        if ((mkdir(folder.c_str(), 0777) && errno != EEXIST) ||
            (mkdir(target.c_str(), 0777) && errno != EEXIST)) {
          complete = false;
          continue;
        }

        const char *words[] = {"fstype", "nullfs", "from",
                               source,   "fspath", target.c_str()};

        struct iovec iov[6];

        for (unsigned i = 0; i < 6; ++i)
          iov[i] = {const_cast<char *>(words[i]), strlen(words[i]) + 1};

        if (nmount(iov, 6, 0)) {
          int saved = errno;

          rmdir(target.c_str());
          hen_log(ERROR, "[Mounts] %s -> %s failed: errno=%d", source,
                  target.c_str(), saved);
          complete = false;
          continue;
        }

        struct statfs fs {};

        if (statfs(target.c_str(), &fs) || strcmp(fs.f_fstypename, "nullfs") ||
            target != fs.f_mntonname || strcmp(source, fs.f_mntfromname)) {
          unmount(target.c_str(), 0);
          rmdir(target.c_str());
          return "Cannot verify new drive mount";
        }

        records.push_back({{"source", source},
                           {"target", target},
                           {"fsid0", fs.f_fsid.val[0]},
                           {"fsid1", fs.f_fsid.val[1]}});

        if (!save_mounts(records)) {
          unmount(target.c_str(), 0);
          rmdir(target.c_str());
          return "Cannot record new drive mount";
        }

        hen_log(PASS, "[Mounts] %s mounted at %s", source, target.c_str());
      }
    }
  }

  external_settled = !enabled || (ready && complete);

  return json({{"enabled", enabled},
               {"mounted", records.size()},
               {"pending_release", busy},
               {"title_id", running ? app.tid : ""}})
      .dump();
}

bool drives_settled() {
  std::lock_guard<std::mutex> guard(mount_mutex);

  return external_settled;
}

#endif

#ifdef __PROSPERO__

bool mount_nullfs(const char *src, const char *dst) {
  iovec iov[] = {BUILD_IOVEC("fstype"), BUILD_IOVEC("nullfs"),
                 BUILD_IOVEC("from"),   BUILD_IOVEC(src),
                 BUILD_IOVEC("fspath"), BUILD_IOVEC(dst)};

  return nmount((struct iovec *)iov, sizeof(iov) / sizeof(iov[0]), 0) == 0;
}

static std::vector<std::string> sandbox_mount_sources() {
  std::vector<std::string> sources;

  for (const char *source : external_mount_sources)
    sources.push_back(source);

  sources.push_back(USER_DATA_DIR);

  return sources;
}

static constexpr const char *owned_mounts_file = SYS_TMP "sandbox_mounts.txt";
static constexpr const char *drive_folder = "mnt/";
static std::mutex owned_mutex;
static std::vector<std::string> owned_targets;
static bool owned_loaded = false;

static std::string mount_key(std::string path) {
  while (path.size() > 1 && path.back() == '/')
    path.pop_back();

  return path;
}

static void load_owned_mounts() {
  if (owned_loaded)
    return;

  owned_loaded = true;

  FILE *file = fopen(owned_mounts_file, "r");

  if (!file)
    return;

  char line[512];

  while (fgets(line, sizeof(line), file)) {
    std::string path = line;

    while (!path.empty() && (path.back() == '\n' || path.back() == '\r'))
      path.pop_back();

    if (path.starts_with(SANDBOX_DIR))
      owned_targets.push_back(mount_key(path));
  }

  fclose(file);
}

static void save_owned_mounts() {
  std::string text;

  for (const std::string &path : owned_targets)
    text += path + "\n";

  if (text.empty())
    unlink(owned_mounts_file);
  else if (!write_asset(owned_mounts_file, (const uint8_t *)text.data(),
                        text.size()))
    hen_log(WARN, "[Mounts] Could not save %s", owned_mounts_file);
}

static bool owns_mount(const std::string &target) {
  std::lock_guard<std::mutex> guard(owned_mutex);

  load_owned_mounts();

  return std::find(owned_targets.begin(), owned_targets.end(),
                   mount_key(target)) != owned_targets.end();
}

static void set_owned(const std::string &target, bool owned) {
  std::lock_guard<std::mutex> guard(owned_mutex);

  load_owned_mounts();

  const std::string key = mount_key(target);
  auto it = std::find(owned_targets.begin(), owned_targets.end(), key);

  if (owned == (it != owned_targets.end()))
    return;

  if (owned)
    owned_targets.push_back(key);
  else
    owned_targets.erase(it);

  save_owned_mounts();
}

static std::vector<std::string> drive_targets(const std::string &prefix,
                                              const std::string &source) {
  const std::string name = base_name(source);

  return {prefix + (external_drive(source) ? drive_folder : "") + name};
}

static bool game_sandbox(const std::string &name) {
  return name.starts_with("CUSA") || name.starts_with("PPSA");
}

static std::mutex waiting_mutex;
static std::vector<std::string> waiting;

static void note_disconnected(const std::string &source,
                              const std::string &target) {
  std::lock_guard<std::mutex> guard(waiting_mutex);

  if (std::find(waiting.begin(), waiting.end(), target) != waiting.end())
    return;

  waiting.push_back(target);

  hen_log(INFO, "[Mounts] %s was disconnected; %s stays until the game closes",
          source.c_str(), target.c_str());
}

static void forget_disconnected(const std::string &target) {
  std::lock_guard<std::mutex> guard(waiting_mutex);

  std::erase(waiting, target);
}

static std::mutex mount_lock;

static bool mount_drive_at(const char *source, const std::string &target) {
  std::lock_guard<std::mutex> guard(mount_lock);

  if (dir_has_entries(target.c_str()) || mounted_at(target))
    return false;

  mkdir(target.c_str(), 0777);

  if (mount_nullfs(source, target.c_str())) {
    set_owned(target, true);
    hen_log(PASS, "[Mounts] %s mounted at %s", source, target.c_str());
    return true;
  }

  rmdir(target.c_str());

  return false;
}

static bool unmount_drive_at(const std::string &target) {
  if (!owns_mount(target))
    return false;

  bool released = unmount(target.c_str(), 0) == 0 ||
                  unmount(target.c_str(), MNT_FORCE) == 0;

  if (released)
    hen_log(INFO, "[Mounts] Released %s", target.c_str());

  if (released || errno == EINVAL || errno == ENOENT) {
    set_owned(target, false);
    forget_disconnected(target);
  }

  rmdir(target.c_str());

  return released;
}

static constexpr int64_t kSandboxSettleSeconds = 10;

static bool sandbox_settled(const std::string &sandbox,
                            const std::vector<process_info> &processes) {
  std::string name = sandbox;

  while (!name.empty() && name.back() == '/')
    name.pop_back();

  name = base_name(name);

  const size_t cut = name.rfind('_');

  if (cut == std::string::npos || !cut)
    return false;

  const std::string tid = name.substr(0, cut);
  const int64_t now = time(nullptr);

  for (const process_info &process : processes)
    if (process.tid == tid && process.name != "SceSysCore.elf" &&
        !(process.flags & (P_PPWAIT | P_INEXEC | P_WEXIT | P_WKILLED)) &&
        (process.state == SRUN || process.state == SSLEEP) &&
        now - process.start_seconds >= kSandboxSettleSeconds)
      return true;

  return false;
}

static std::vector<std::string> sandbox_dirs(const std::string &tid) {
  std::vector<std::string> dirs;
  std::vector<std::string> names;

  list_dir(SANDBOX_DIR, names);

  const std::string prefix = tid.empty() ? "" : tid + "_";

  for (const std::string &name : names)
    if (name.starts_with(prefix))
      dirs.push_back(std::string(SANDBOX_DIR) + name + "/");

  std::sort(dirs.begin(), dirs.end());

  return dirs;
}

int unmount_sandboxes() {
  int removed = unmount_drives();
  const std::string data = base_name(USER_DATA_DIR);

  for (const std::string &sandbox : sandbox_dirs("")) {
    if (unmount_drive_at(sandbox + data))
      removed++;

    if (unmount_drive_at(sandbox + "system_tmp/" + data))
      removed++;
  }

  return removed;
}

int unmount_drives() {
  std::vector<std::string> sandboxes = sandbox_dirs("");
  int removed = 0;

  for (const char *source : external_mount_sources) {
    std::string name = base_name(source);

    if (unmount_drive_at(std::string(SYSTEM_TMP) + name))
      removed++;

    for (const std::string &sandbox : sandboxes) {
      if (unmount_drive_at(sandbox + drive_folder + name))
        removed++;

      if (unmount_drive_at(sandbox + "system_tmp/" + name))
        removed++;
    }
  }

  for (const std::string &sandbox : sandboxes)
    if (game_sandbox(sandbox.substr(strlen(SANDBOX_DIR))))
      rmdir((sandbox + drive_folder).c_str());

  return removed;
}

static bool sandbox_is_live(const std::string &sandbox);

static std::string mount_into_sandbox(const std::string &tid, bool early) {
  std::vector<std::string> sandboxes = sandbox_dirs(tid);

  if (sandboxes.empty())
    return "";

  const std::string &live = sandboxes.back();
  bool present = false;

  if (early ? !sandbox_is_live(live) : !sandbox_settled(live, proc_list()))
    return "";

  for (const char *entry : external_mount_sources) {
    const std::string source = entry;
    const bool connected = dir_has_entries(entry);

    for (const std::string &target : drive_targets(live, source)) {
      if (!connected) {
        if (owns_mount(target)) {
          present = true;
          note_disconnected(source, target);
        }

        continue;
      }

      forget_disconnected(target);

      if (dir_has_entries(target.c_str()) || mounted_at(target)) {
        present = true;
        continue;
      }

      if (target.starts_with(live + drive_folder))
        mkdir((live + drive_folder).c_str(), 0777);

      if (!mount_drive_at(source.c_str(), target))
        continue;

      present = true;
    }
  }

  return present ? live : "";
}

std::string mount_drives_for_app(const std::string &tid) {
  return mount_into_sandbox(tid, false);
}

std::string mount_drives_now(const std::string &tid) {
  return mount_into_sandbox(tid, true);
}

bool drives_pending(const std::string &tid) {
  bool connected = false;

  for (const char *source : external_mount_sources)
    connected = connected || dir_has_entries(source);

  if (!connected)
    return false;

  const std::vector<std::string> sandboxes = sandbox_dirs(tid);

  if (sandboxes.empty() || !sandbox_is_live(sandboxes.back()))
    return true;

  for (const char *source : external_mount_sources)
    if (dir_has_entries(source))
      for (const std::string &target : drive_targets(sandboxes.back(), source))
        if (!dir_has_entries(target.c_str()) && !mounted_at(target))
          return true;

  return false;
}

std::string app_sandbox_path(const std::string &tid, const std::string &path) {
  std::vector<std::string> sandboxes = sandbox_dirs(tid);

  if (sandboxes.empty())
    return "";

  std::string relative = path;

  while (!relative.empty() && relative[0] == '/')
    relative.erase(0, 1);

  return sandboxes.back() + relative;
}

static bool sandbox_is_live(const std::string &sandbox) {
  return path_exists((sandbox + "app0").c_str());
}

int mount_data_everywhere() {
  if (!dir_has_entries(USER_DATA_DIR))
    return 0;

  const std::string name = base_name(USER_DATA_DIR);
  int mounted = 0;
  const std::vector<process_info> processes = proc_list();

  for (const std::string &sandbox : sandbox_dirs("")) {
    const std::string title = sandbox.substr(strlen(SANDBOX_DIR));

    if ((!title.starts_with("CUSA") && !title.starts_with("PPSA")) ||
        !sandbox_is_live(sandbox) || !sandbox_settled(sandbox, processes))
      continue;

    if (mount_drive_at(USER_DATA_DIR, sandbox + name))
      mounted++;
  }

  return mounted;
}

bool mount_data_now(const std::string &tid) {
  if (!dir_has_entries(USER_DATA_DIR))
    return false;

  const std::vector<std::string> sandboxes = sandbox_dirs(tid);

  if (sandboxes.empty() || !sandbox_is_live(sandboxes.back()))
    return false;

  const std::string target = sandboxes.back() + base_name(USER_DATA_DIR);

  if (dir_has_entries(target.c_str()))
    return true;

  if (!mount_drive_at(USER_DATA_DIR, target))
    return false;

  return true;
}

int unmount_drives_in(const std::string &sandbox_tmp) {
  int removed = 0;

  for (const std::string &source : sandbox_mount_sources())
    for (const std::string &target : drive_targets(sandbox_tmp, source))
      if (unmount_drive_at(target))
        removed++;

  return removed;
}

static constexpr int reap_attempts = 30;
static constexpr uint64_t reap_grace_ms = 45000;
static std::map<std::string, int> reaping;
static std::map<std::string, uint64_t> dead_since;
static std::vector<std::string> abandoned;

static int release_tree(const std::string &path, bool force) {
  struct statfs *mounts = nullptr;
  const int count = getmntinfo(&mounts, MNT_NOWAIT);
  const std::string prefix = path + "/";
  std::vector<std::string> targets;
  int released = 0;

  for (int i = 0; i < count; ++i) {
    const std::string target = mounts[i].f_mntonname;

    if (target == path || target.starts_with(prefix))
      targets.push_back(target);
  }

  std::sort(targets.begin(), targets.end(),
            [](const std::string &a, const std::string &b) {
              return a.size() > b.size();
            });

  for (const std::string &target : targets)
    if (!unmount(target.c_str(), force ? MNT_FORCE : 0)) {
      released++;
    } else {
      hen_log(WARN, "[Mounts] Cannot unmount %s (errno %d%s)", target.c_str(),
              errno, force ? ", forced" : "");
    }

  if (targets.empty())
    hen_log(DEBUG, "[Mounts] %s has no mounts", path.c_str());

  return released;
}

static bool remove_empty_tree(const std::string &path) {
  std::vector<std::string> names;

  if (list_dir(path, names))
    for (const std::string &name : names) {
      const std::string child = path + "/" + name;
      struct stat st {};

      if (!lstat(child.c_str(), &st) && S_ISDIR(st.st_mode))
        remove_empty_tree(child);
    }

  return !rmdir(path.c_str());
}

static bool title_running(const std::string &tid,
                          const std::vector<process_info> &processes) {
  for (const process_info &process : processes)
    if (process.tid == tid && process.state != SZOMB)
      return true;

  return false;
}

int reap_sandboxes(const std::string &keep) {
  std::vector<std::string> names;

  if (!list_dir(SANDBOX_DIR, names))
    return 0;

  const std::vector<process_info> processes = proc_list();
  int released = 0;
  int removed = 0;

  std::erase_if(reaping, [](const auto &entry) {
    return access(entry.first.c_str(), F_OK) != 0;
  });

  std::erase_if(dead_since, [](const auto &entry) {
    return access(entry.first.c_str(), F_OK) != 0;
  });

  for (const std::string &name : names) {
    if (!game_sandbox(name) || name.size() < 11)
      continue;

    const std::string path = std::string(SANDBOX_DIR) + name;

    if (!keep.empty() && (path + "/") == keep)
      continue;

    if (std::find(abandoned.begin(), abandoned.end(), path) != abandoned.end())
      continue;

    if (title_running(name.substr(0, name.rfind('_')), processes)) {
      dead_since.erase(path);
      continue;
    }

    const uint64_t now = uptime_ms();
    const auto seen = dead_since.try_emplace(path, now).first;

    if (now - seen->second < reap_grace_ms)
      continue;

    const int attempt = reaping[path];

    released += release_tree(path, attempt >= reap_attempts / 2);

    if (remove_empty_tree(path)) {
      reaping.erase(path);
      removed++;
      continue;
    }

    hen_log(WARN, "[Mounts] %s not removed yet (attempt %d, errno %d)",
            path.c_str(), attempt + 1, errno);

    if (++reaping[path] >= reap_attempts) {
      hen_log(ERROR, "[Mounts] %s will not go away (errno %d)", path.c_str(),
              errno);
      reaping.erase(path);
      abandoned.push_back(path);
    }
  }

  if (released)
    hen_log(INFO, "[Mounts] Released %d mount(s) from closed sandboxes",
            released);

  if (removed)
    hen_log(INFO, "[Mounts] Removed %d closed sandbox folder(s)", removed);

  return released;
}

#endif
