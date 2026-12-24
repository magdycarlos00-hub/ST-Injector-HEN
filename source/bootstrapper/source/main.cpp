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
#include "globals.h"
#include "hooks.h"
#include "ipc.h"
#include "log.h"
#include "payload.h"
#include "process.h"
#include "shellui.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

static bool asset_matches(const char *path, const uint8_t *data, size_t size) {
  int fd = open(path, O_RDONLY);

  if (fd < 0)
    return false;

  struct stat st {};

  bool same = !fstat(fd, &st) && (size_t)st.st_size == size;
  uint8_t buffer[16384];
  size_t used = 0;

  while (same && used < size) {
    ssize_t count = read(fd, buffer, sizeof(buffer));

    if (count < 0 && errno == EINTR)
      continue;

    same = count > 0 && used + count <= size &&
           !memcmp(buffer, data + used, count);
    used += count > 0 ? count : 0;
  }

  close(fd);

  return same && used == size;
}

static bool extract_asset(const char *out_dir, const char *filename,
                          const uint8_t *data, size_t size, bool overwrite) {
  if (!out_dir || !filename || !data || !size)
    return false;

  if (mkdir(out_dir, 0777) && errno != EEXIST) {
    hen_log(ERROR, "[Boot] Cannot create %s for %s: errno=%d (%s)", out_dir,
            filename, errno, strerror(errno));
    return false;
  }

  std::string path = out_dir;

  if (path.empty() || path.back() != '/')
    path += '/';

  path += filename;

  if (!overwrite && path_exists(path.c_str()))
    return true;

  if (overwrite && asset_matches(path.c_str(), data, size))
    return true;

  if (write_asset(path.c_str(), data, size))
    return true;

  hen_log(ERROR, "[Boot] Cannot extract %s: errno=%d (%s)", path.c_str(), errno,
          strerror(errno));

  return false;
}

static void remove_tree(const std::string &path, int depth) {
  DIR *dir = opendir(path.c_str());

  if (!dir)
    return;

  std::vector<std::string> names;

  while (dirent *entry = readdir(dir))
    if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, ".."))
      names.push_back(entry->d_name);

  closedir(dir);

  const std::string base = path.back() == '/' ? path : path + "/";

  for (const std::string &name : names) {
    const std::string child = base + name;

    struct stat info {};

    if (depth < 4 && !lstat(child.c_str(), &info) && S_ISDIR(info.st_mode))
      remove_tree(child, depth + 1);
    else
      unlink(child.c_str());
  }

  rmdir(path.c_str());
}

using icon_visitor = void (*)(const std::string &name, const uint8_t *data,
                              size_t size);

static void extract_icon_pack(const uint8_t *data, size_t size,
                              icon_visitor each = nullptr) {
  remove_tree(ICONS_DIR, 0);

  mkdir(ICONS_DIR, 0777);

  if (size < 12 || memcmp(data, "NXHI", 4) != 0) {
    hen_log(FAIL, "[Icons] The icon pack is missing or malformed");
    return;
  }

  uint32_t count = 0;

  memcpy(&count, data + 8, sizeof(count));

  size_t pos = 12;
  uint32_t written = 0;

  for (uint32_t i = 0; i < count; i++) {
    uint16_t name_length = 0;

    if (pos + sizeof(name_length) > size)
      break;

    memcpy(&name_length, data + pos, sizeof(name_length));
    pos += sizeof(name_length);

    uint32_t blob = 0;

    if (pos + name_length + sizeof(blob) > size)
      break;

    std::string name((const char *)data + pos, name_length);

    pos += name_length;

    memcpy(&blob, data + pos, sizeof(blob));
    pos += sizeof(blob);

    if (pos + blob > size)
      break;

    if (extract_asset(ICONS_DIR, name.c_str(), data + pos, blob, true))
      written++;

    if (each)
      each(name, data + pos, blob);

    pos += blob;
  }

  if (written != count)
    hen_log(WARN, "[Icons] Extracted %u of %u icons to %s", written, count,
            ICONS_DIR);
}

#define EXTRACT_ASSET(out_dir, filename, name, overwrite)                      \
  extract_asset(out_dir, filename, name##_start, name##_size, overwrite)

static void log_line(const char *line) { hen_log(INFO, "%s", line); }

static bool launch_latest() {
  std::vector<uint8_t> image;

  if (!config_enabled("debug.load_latest")) {
    hen_log(INFO,
            "[Update] debug.load_latest is off; " UPDATE_FILE " is not loaded");
    return false;
  }

  if (!read_payload(UPDATE_FILE, image))
    return false;

  const release_tag latest = image_release(image.data(), image.size());
  const release_tag running = running_release();
  const int order = compare_release(latest, running);

  if (latest.build < 0 || order < 0) {
    hen_log(INFO, "[Update] Removing " UPDATE_FILE " (%s); %s is newer",
            latest.build < 0 ? "no release tag" : release_text(latest).c_str(),
            release_text(running).c_str());
    unlink(UPDATE_FILE);

    return false;
  }

  if (!order)
    return false;

  hen_log(INFO, "[Update] " UPDATE_FILE " is %s, newer than %s; loading it",
          release_text(latest).c_str(), release_text(running).c_str());

  if (port_open(ELFLDR_PORT) && relay_elf(image.data(), image.size()))
    return true;

#ifdef __PROSPERO__
  if (spawn_payload(NAME ".elf", image.data(), image.size()) > 0)
    return true;
#endif

  hen_log(WARN, "[Update] Could not start " UPDATE_FILE "; booting %s",
          release_text(running).c_str());

  return false;
}

#ifdef __ORBIS__

#include "kstuff.h"

DECLARE_ASSET(daemon_elf)
DECLARE_ASSET(shellui_elf)

DECLARE_ASSET(binldr_elf)
DECLARE_ASSET(elfldr_ps4_bin)
DECLARE_ASSET(elfldr_ps4_elf)
DECLARE_ASSET(ftpsrv_elf)
DECLARE_ASSET(klogsrv_elf)
DECLARE_ASSET(websrv_elf)
DECLARE_ASSET(shsrv_elf)
DECLARE_ASSET(rpcsrv_elf)
DECLARE_ASSET(gdbsrv_elf)

DECLARE_ASSET(icons_pack)

__attribute__((used)) static volatile char stub_loader_flag[] =
    "NEXHEN_STUB_LOADER=0";

static void cleanup_update_files() {
  unlink(ASSETS_DIR "daemon.previous.elf");

  if (DIR *assets = opendir(ASSETS_DIR)) {
    while (dirent *entry = readdir(assets)) {
      const size_t length = strlen(entry->d_name);

      if (length > 4 && !strcmp(entry->d_name + length - 4, ".tmp"))
        unlink((std::string(ASSETS_DIR) + entry->d_name).c_str());
    }

    closedir(assets);
  }

  DIR *directory = opendir(HEN_DIRECTORY);

  if (!directory)
    return;

  while (dirent *entry = readdir(directory)) {
    int owner = 0;
    unsigned sequence = 0;
    int end = 0;

    sscanf(entry->d_name, "payload-%d-%u.bin%n", &owner, &sequence, &end);

    if (!end || (entry->d_name[end] && strcmp(entry->d_name + end, ".tmp")) ||
        owner <= 0)
      continue;

    errno = 0;

    if (kill(owner, 0) == -1 && errno == ESRCH) {
      std::string path = std::string(HEN_DIRECTORY) + entry->d_name;

      unlink(path.c_str());
    }
  }

  closedir(directory);
}

struct UpdateRecovery {
  bool active = false, complete = false;
  pid_t replacement = -1;
  std::vector<uint8_t> daemon, shellui;

  bool prepare() {
    bool replacing = find_proc_by_name(NAME " Daemon") > 0;

    if (!write_asset(UPDATE_PENDING_MARKER,
                     reinterpret_cast<const uint8_t *>("1"), 1)) {
      hen_log(ERROR, "[Update] Cannot write " UPDATE_PENDING_MARKER);
      return false;
    }

    hen_log(INFO, "[Update] %s",
            replacing ? "A daemon is running; this load replaces it"
                      : "No daemon is running; this is a fresh boot");

    if (!replacing)
      return true;

    if (!read_payload(ASSETS_DIR "daemon.elf", daemon)) {
      daemon.clear();

      hen_log(WARN, "[Update] Cannot back up " ASSETS_DIR
                    "daemon.elf; a failed update cannot restore the running "
                    "version");
    }

    read_payload(ASSETS_DIR "shellui.elf", shellui);

    if (shellui.empty())
      hen_log(WARN, "[Update] Cannot back up " ASSETS_DIR
                    "shellui.elf; a failed update restores the daemon only");

    active = true;

    pid_t old = find_proc_by_name(NAME " Daemon");

    if (old > 0) {
      kill(old, SIGTERM);

      if (!wait_for(10000, 100,
                    [] { return find_proc_by_name(NAME " Daemon") <= 0; })) {
        hen_log(ERROR, "[Update] Old daemon has not stopped; update aborted");
        unlink(UPDATE_PENDING_MARKER);
        return false;
      }
    }

    return true;
  }

  ~UpdateRecovery() {
    if (!active) {
      unlink(UPDATE_PENDING_MARKER);
      return;
    }

    if (!complete && daemon.empty()) {
      hen_log(FAIL, "[Update] The update did not complete and there is no "
                    "previous daemon to restore");
    } else if (!complete) {
      if (replacement > 0 && find_proc_by_name(NAME " Daemon") == replacement) {
        kill(replacement, SIGTERM);

        wait_for(10000, 100, [&] {
          return find_proc_by_name(NAME " Daemon") != replacement;
        });
      }

      bool restored =
          write_asset(ASSETS_DIR "daemon.elf", daemon.data(), daemon.size());

      if (!shellui.empty())
        restored &= write_asset(ASSETS_DIR "shellui.elf", shellui.data(),
                                shellui.size());

      if (restored && find_proc_by_name(NAME " Daemon") <= 0)
        restored =
            spawn_payload(NAME " Daemon", daemon.data(), daemon.size()) > 0;

      hen_log(restored ? PASS : FAIL, "[Update] Previous daemon recovery %s",
              restored ? "complete" : "FAILED");
    }

    unlink(UPDATE_PENDING_MARKER);
    unlink(ASSETS_DIR "daemon.previous.elf");
  }
};

static bool extract_assets() {
  if ((mkdir(HEN_DIRECTORY, 0755) && errno != EEXIST) ||
      (mkdir(ASSETS_DIR, 0755) && errno != EEXIST)) {
    hen_log(ERROR, "[Boot] mkdir failed: errno=%d (%s)", errno,
            strerror(errno));
    return false;
  }

  extract_icon_pack(icons_pack_start, icons_pack_size);

  return EXTRACT_ASSET(ASSETS_DIR, "daemon.elf", daemon_elf, true) &&
         EXTRACT_ASSET(ASSETS_DIR, "shellui.elf", shellui_elf, true) &&
         EXTRACT_ASSET(ASSETS_DIR, "binldr.elf", binldr_elf, true) &&
         EXTRACT_ASSET(ASSETS_DIR, "elfldr.bin", elfldr_ps4_bin, true) &&
         EXTRACT_ASSET(ASSETS_DIR, "elfldr.elf", elfldr_ps4_elf, true) &&
         EXTRACT_ASSET(ASSETS_DIR, "ftpsrv.elf", ftpsrv_elf, true) &&
         EXTRACT_ASSET(ASSETS_DIR, "klogsrv.elf", klogsrv_elf, true) &&
         EXTRACT_ASSET(ASSETS_DIR, "websrv.elf", websrv_elf, true) &&
         EXTRACT_ASSET(ASSETS_DIR, "shsrv.elf", shsrv_elf, true) &&
         EXTRACT_ASSET(ASSETS_DIR, "rpcsrv.elf", rpcsrv_elf, true) &&
         EXTRACT_ASSET(ASSETS_DIR, "gdbsrv.elf", gdbsrv_elf, true);
}

static bool start_daemon() {
  if (find_proc_by_name(NAME " Daemon") > 0) {
    hen_log(WARN, "[Boot] A daemon is already running; not starting the "
                  "bundled one");
    return true;
  }

  if (spawn_payload(NAME " Daemon", daemon_elf_start, daemon_elf_size) < 0) {
    hen_log(ERROR,
            "[Boot] Daemon launch failed: errno=%d (%s); see loader records "
            "above",
            errno, strerror(errno));
    return false;
  }

  return true;
}

static void escape_sandbox() {
  if (access(DATA_DIR, F_OK) == 0)
    return;

  proc_creds *creds = jailbreak_process(getpid());

  if (!creds)
    hen_log(FAIL, "[Boot] Sandbox escape failed");

  release_creds(creds);
}

static bool goldhen_host(const process_info &process) {
  static const char *const hosts[] = {"SceCloudClientDaemo", "ScePartyDaemon"};

  for (const char *host : hosts)
    if (process.name.starts_with(host))
      return true;

  return false;
}

static bool goldhen_loaded() {
  constexpr int kGoldHenSyscall = 200;
  constexpr long kCmdPrint = 2, kCmdIsLoaded = 6;

  struct sigaction ignore {
  }, previous{};

  ignore.sa_handler = SIG_IGN;
  sigaction(SIGSYS, &ignore, &previous);

  const bool loaded = ps_syscall(kGoldHenSyscall, kCmdIsLoaded, nullptr) == 1 ||
                      ps_syscall(kGoldHenSyscall, kCmdPrint, "LEGACY") == 0;

  sigaction(SIGSYS, &previous, nullptr);

  return loaded;
}

static void stop_goldhen_hosts() {
  hen_log(INFO, "[Boot] GoldHEN is loaded; stopping the processes it runs its "
                "servers and payloads in");

  for (const process_info &process : proc_list()) {
    if (!goldhen_host(process))
      continue;

    if (process.process_id == getpid()) {
      hen_log(INFO, "[Boot] Running inside '%s'; leaving it alone",
              process.name.c_str());
      continue;
    }

    int result = kill(process.process_id, SIGKILL);

    hen_log(INFO,
            "[Boot] Stopping '%s' (pid %d), where GoldHEN runs its servers and "
            "payloads: %s",
            process.name.c_str(), (int)process.process_id,
            result ? strerror(errno) : "killed");

    wait_for(5000, 100, [&] { return proc_name(process.process_id).empty(); });
  }
}

int main() {
  hen_tmp_prepare();
  sceKernelSetProcessName(NAME " Bootstrapper");

  escape_sandbox();
  clear_logs();
  hen_log_init("bootstrapper");
  set_logger(log_line);
  hen_log(INFO, "[Boot] " NAME " PS4 %s build %s starting", version_name,
          build_number);

  if (launch_latest())
    return 0;

  UpdateRecovery recovery;

  if (!recovery.prepare())
    return 1;

  if (!stop_shellui())
    return 1;

  if (!extract_assets()) {
    hen_log(ERROR, NAME " PS4: asset extraction failed");
    return 1;
  }

  const bool goldhen = goldhen_loaded();

  if (goldhen)
    stop_goldhen_hosts();

  const bool stub_loader =
      stub_loader_flag[sizeof(stub_loader_flag) - 2] == '1';

  if (stub_loader)
    hen_log(INFO, "[Boot] The stub started the bundled loader; keeping it");

  if (!start_elfldr(!stub_loader)) {
    hen_log(ERROR, NAME " PS4: elfldr startup failed; check klog");
    return 1;
  }

  if (goldhen) {
    hen_log(INFO, "[Boot] GoldHEN's kernel patches stay and kstuff is skipped");
  } else {
    kstuff_set_logger(log_line);
    kstuff_set_patch_hook(record_patch);

    if (kstuff_apply())
      hen_log(WARN, "[Boot] kstuff incomplete: errno=%d (%s); continuing",
              errno, strerror(errno));
  }

  if (!start_daemon())
    return 1;

  recovery.replacement = find_proc_by_name(NAME " Daemon");
  hen_log(DEBUG, "[Boot] Daemon is pid %d; waiting for ShellUI to acknowledge",
          (int)recovery.replacement);

  if (!wait_shellui(recovery.replacement)) {
    hen_log(FAIL, "[Boot] ShellUI startup was not acknowledged");
    return 1;
  }

  hen_log(PASS, "[Boot] Daemon and ShellUI startup acknowledged");

  recovery.complete = true;
  unlink(UPDATE_PENDING_MARKER);
  cleanup_update_files();

  return 0;
}

#endif

#ifdef __PROSPERO__

#include <sys/uio.h>

extern "C" {
#include "elfldr.h"
}

DECLARE_ASSET(logo_sicon_png)
DECLARE_ASSET(daemon_elf)
DECLARE_ASSET(shellui_elf)

DECLARE_ASSET(elfldr_ps5_elf)
DECLARE_ASSET(ftpsrv_elf)
DECLARE_ASSET(klogsrv_elf)
DECLARE_ASSET(websrv_elf)
DECLARE_ASSET(shsrv_elf)
DECLARE_ASSET(rpcsrv_elf)
DECLARE_ASSET(gdbsrv_elf)

DECLARE_ASSET(kstuff_ng_elf)

DECLARE_ASSET(icons_pack)

static int acquire_bootstrap_lock() {
  const int fd = open(SYS_TMP "bootstrap.lock", O_CREAT | O_RDWR, 0666);

  if (fd < 0)
    return -1;

  struct flock lock {};

  lock.l_type = F_WRLCK;
  lock.l_whence = SEEK_SET;

  if (fcntl(fd, F_SETLK, &lock) < 0) {
    const int saved_errno = errno;

    close(fd);
    errno = saved_errno;

    return -1;
  }

  return fd;
}

static bool remount_fs(const char *dev, const char *path) {
  iovec iov[] = {BUILD_IOVEC("fstype"),    BUILD_IOVEC("exfatfs"),
                 BUILD_IOVEC("fspath"),    BUILD_IOVEC(path),
                 BUILD_IOVEC("from"),      BUILD_IOVEC(dev),
                 BUILD_IOVEC("large"),     BUILD_IOVEC("yes"),
                 BUILD_IOVEC("timezone"),  BUILD_IOVEC("static"),
                 BUILD_IOVEC("async"),     {NULL, 0},
                 BUILD_IOVEC("ignoreacl"), {NULL, 0}};

  return nmount((struct iovec *)iov, sizeof(iov) / sizeof(iov[0]),
                MNT_UPDATE) == 0;
}

#define LOADER_PID_FILE SYS_TMP "loader.pid"

struct service_image {
  uint8_t *start;
  size_t size;
};

static service_image service_asset(int id) {
  switch (id) {
  case ELFLDR:
    return {elfldr_ps5_elf_start, elfldr_ps5_elf_size};
  case FTPSRV:
    return {ftpsrv_elf_start, ftpsrv_elf_size};
  case KLOGSRV:
    return {klogsrv_elf_start, klogsrv_elf_size};
  case WEBSRV:
    return {websrv_elf_start, websrv_elf_size};
  case SHSRV:
    return {shsrv_elf_start, shsrv_elf_size};
  case RPCSRV:
    return {rpcsrv_elf_start, rpcsrv_elf_size};
  case GDBSRV:
    return {gdbsrv_elf_start, gdbsrv_elf_size};
  default:
    return {nullptr, 0};
  }
}

static pid_t own_loader() {
  const std::string text = read_text_file(LOADER_PID_FILE);

  return text.empty() ? -1 : (pid_t)atoi(text.c_str());
}

static bool start_service(const service_definition &service) {
  if (!service.file)
    return true;

  const std::string path = ASSETS_DIR + std::string(service.file);
  const std::string config = std::string("services.") + service.key;
  pid_t previous = -1;

  if (service.id == ELFLDR) {
    if (!config_enabled(config)) {
      hen_log(WARN,
              "[Boot] %s is off in the config; the ELF Loader is not "
              "started",
              config.c_str());
      return true;
    }

    previous = find_proc_by_name(service.file);

    if (previous > 0 && previous == own_loader() && port_open(service.port)) {
      hen_log(INFO,
              "[Boot] Our ELF Loader is already running (pid %d); "
              "keeping it",
              (int)previous);
      return true;
    }

    if (previous > 0)
      hen_log(INFO, "[Boot] Replacing the running ELF Loader (pid %d)",
              (int)previous);
  } else if (find_proc_by_name(service.file) > 0 ||
             (service.port > 0 && port_open(service.port))) {
    toggle_config(config, true);
    return true;
  }

  if (service.id != ELFLDR && !config_enabled(config)) {
    hen_log(DEBUG, "[Boot] %s is off in the config; %s is skipped",
            config.c_str(), service.file);
    return true;
  }

  const service_image image = service_asset(service.id);

  if (!run_payload(service.file, service.port, path.c_str(), image.start,
                   image.size)) {
    hen_log(ERROR,
            "[Boot] Could not start %s from %s or the bundled copy "
            "(%llu bytes)",
            service.file, path.c_str(), (unsigned long long)image.size);
    notify("Failed to start %s!", service.key);
    return false;
  }

  if (service.id == ELFLDR) {
    pid_t loader = -1;
    const bool started = wait_for(8000, 100, [&] {
      loader = find_proc_by_name(service.file);

      return loader > 0 && loader != previous &&
             (previous <= 0 || kill(previous, 0)) && port_open(service.port);
    });

    if (started) {
      const std::string text = std::to_string(loader);

      write_asset(LOADER_PID_FILE,
                  reinterpret_cast<const uint8_t *>(text.data()), text.size());
      hen_log(PASS, "[Boot] ELF Loader is running (pid %d)", (int)loader);

      return true;
    }

    if (previous > 0 && port_open(service.port)) {
      hen_log(WARN, "[Boot] The running ELF Loader was not replaced; "
                    "keeping it");
      return true;
    }

    hen_log(ERROR, "[Boot] ELF Loader did not become ready; aborting boot");

    return false;
  }

  return true;
}

static bool kernel_patched() {
  uint8_t probe[0x10]{};

  return sceKernelMprotect(probe, sizeof(probe), 0x7) >= 0;
}

static const uint16_t kKstuffNg[] = {
    0x0100, 0x0101, 0x0102, 0x0112, 0x0114, 0x0200, 0x0220, 0x0225, 0x0226,
    0x0230, 0x0250, 0x0270, 0x0300, 0x0310, 0x0320, 0x0321, 0x0400, 0x0402,
    0x0403, 0x0450, 0x0451, 0x0500, 0x0502, 0x0510, 0x0550, 0x0600, 0x0602,
    0x0650, 0x0700, 0x0701, 0x0720, 0x0740, 0x0760, 0x0761, 0x0800, 0x0820,
    0x0840, 0x0860, 0x0900, 0x0905, 0x0920, 0x0940, 0x0960, 0x1000, 0x1001,
    0x1020, 0x1040, 0x1060, 0x1100, 0x1120, 0x1140, 0x1160, 0x1200, 0x1202,
    0x1220, 0x1240, 0x1260, 0x1270, 0x1300, 0x1320, 0x1340, 0x1342, 0x1360,
};

static bool kstuff_supports(uint32_t fw) {
  for (uint16_t entry : kKstuffNg)
    if (entry == fw)
      return true;

  return false;
}

static void load_kstuff() {
  uint32_t firmware = kernel_get_fw_version() >> 16;

  if (!kstuff_supports(firmware)) {
    hen_log(ERROR, "[Boot] Firmware %x.%02x is not supported by kstuff-ng",
            firmware >> 8, firmware & 0xff);
    return;
  }

  hen_log(INFO, "[Boot] Firmware %x.%02x, using kstuff-ng", firmware >> 8,
          firmware & 0xff);

  if (!run_payload("kstuff-ng.elf", 0, ASSETS_DIR "kstuff-ng.elf",
                   kstuff_ng_elf_start, kstuff_ng_elf_size))
    hen_log(ERROR, "[Kstuff] kstuff-ng.elf could not be started");

  for (int i = 1; i <= 10; ++i) {
    sleep(1);

    if (kernel_patched()) {
      hen_log(PASS, "[Boot] Kernel patches are active");
      return;
    }
  }

  hen_log(ERROR, "[Boot] Kernel patches are not active 10 seconds after "
                 "kstuff-ng was started");
}

static const struct {
  const char *source;
  const char *target;
} kNavItemIcons[] = {
    {"icon_payloads.png", HOMEUI_NAV_ITEM_ICON_1},
    {"icon_plugins.png", HOMEUI_NAV_ITEM_ICON_2},
    {"icon_cheats.png", HOMEUI_NAV_ITEM_ICON_3},
    {"icon_package.png", HOMEUI_NAV_ITEM_ICON_4},
    {"icon_settings.png", HOMEUI_NAV_ITEM_ICON_5},
};

static void install_nav_icon(const std::string &name, const uint8_t *data,
                             size_t size) {
  for (const auto &nav : kNavItemIcons) {
    if (name == nav.source)
      extract_asset(HOMEUI_NAV_ICON_DIR, nav.target, data, size, true);
  }
}

static void extract_assets() {
  mkdir(HEN_DIRECTORY, 0777);
  mkdir(ASSETS_DIR, 0777);
  mkdir(PAYLOAD_DIR, 0777);
  mkdir(PLUGIN_DIR, 0777);
  mkdir(PKGS_DIR, 0777);

  EXTRACT_ASSET("/system_ex/rnps/apps/NPXS40008/assets/src/modules/"
                "categoriesList/assets/texture/",
                RNPS_SICON_NAME ".png", logo_sicon_png, true);

  EXTRACT_ASSET(HOMEUI_NAV_ICON_DIR, HOMEUI_NAV_ICON_FILE, logo_sicon_png,
                true);

  EXTRACT_ASSET(ASSETS_DIR, "daemon.elf", daemon_elf, true);
  EXTRACT_ASSET(ASSETS_DIR, "shellui.elf", shellui_elf, true);

  EXTRACT_ASSET(ASSETS_DIR, "elfldr.elf", elfldr_ps5_elf, true);
  EXTRACT_ASSET(ASSETS_DIR, "ftpsrv.elf", ftpsrv_elf, true);
  EXTRACT_ASSET(ASSETS_DIR, "klogsrv.elf", klogsrv_elf, true);
  EXTRACT_ASSET(ASSETS_DIR, "websrv.elf", websrv_elf, true);
  EXTRACT_ASSET(ASSETS_DIR, "shsrv.elf", shsrv_elf, true);
  EXTRACT_ASSET(ASSETS_DIR, "rpcsrv.elf", rpcsrv_elf, true);
  EXTRACT_ASSET(ASSETS_DIR, "gdbsrv.elf", gdbsrv_elf, true);

  EXTRACT_ASSET(ASSETS_DIR, "kstuff-ng.elf", kstuff_ng_elf, true);

  extract_icon_pack(icons_pack_start, icons_pack_size, install_nav_icon);
}

static const struct {
  const char *prefix;
  const char *name;
} kOtherHens[] = {
    {"etaHEN", "etaHEN or PIZZA-HEN"},
    {"onion_", "onionHEN"},
};

static const char *other_hen(const process_info &process) {
  if (process.process_id == getpid())
    return nullptr;

  for (const auto &hen : kOtherHens)
    if (process.name.starts_with(hen.prefix))
      return hen.name;

  return nullptr;
}

static bool stop_other_hens() {
  bool found = false;

  for (int round = 0; round < 30; round++) {
    bool alive = false;

    for (const process_info &process : proc_list()) {
      const char *hen = other_hen(process);

      if (!hen)
        continue;

      if (!found)
        notify("%s is running— stopping it...", hen);

      alive = found = true;

      int result = kill(process.process_id, SIGKILL);

      hen_log(INFO, "[Boot] Stopping %s process '%s' (pid %d): %s", hen,
              process.name.c_str(), (int)process.process_id,
              result ? strerror(errno) : "killed");
    }

    if (!alive)
      return found;

    usleep(100000);
  }

  hen_log(WARN, "[Boot] Another HEN keeps coming back; carrying on anyway");

  return found;
}

static void restart_shellui() {
  pid_t old = find_proc_by_name("SceShellUI");

  if (old <= 0)
    return;

  hen_log(INFO, "[Boot] Restarting ShellUI (pid %d)", (int)old);
  kill(old, SIGKILL);

  pid_t fresh = -1;

  wait_for(15000, 100, [&] {
    pid_t now = find_proc_by_name("SceShellUI");

    if (now > 0 && now != old)
      fresh = now;

    return fresh > 0;
  });

  if (fresh <= 0) {
    hen_log(WARN, "[Boot] ShellUI has not come back yet");
    return;
  }

  sleep(5);
}

static void stop_previous_daemon() {
  const pid_t old = find_proc_by_name(NAME " Daemon");

  if (old <= 0) {
    hen_log(INFO, "[Boot] No daemon is running; this is a fresh load");
    return;
  }

  hen_log(INFO, "[Boot] A daemon is running (pid %d); this load replaces it",
          (int)old);

  if (!touch_file(DAEMON_RESTART_MARKER))
    hen_log(WARN, "[Boot] Could not mark the daemon handoff as a restart");

  kill_process(NAME " Daemon");

  if (!wait_for(2000, 50, [&] { return kill(old, 0) != 0; }))
    hen_log(WARN,
            "[Boot] The previous daemon (pid %d) is still alive after "
            "2 seconds; starting the new one anyway",
            (int)old);
}

int main() {
  hen_tmp_prepare();
  sceKernelSetProcessName(NAME " Bootstrapper");

  signal(SIGCHLD, SIG_IGN);

  hen_log(INFO, "[Boot] " NAME " PS5 %s build %s starting", version_name,
          build_number);

  elfldr_raise_privileges(getpid());

  if (launch_latest())
    return 0;

  if (acquire_bootstrap_lock() < 0) {
    if (errno == EACCES || errno == EAGAIN)
      hen_log(INFO,
              "[Boot] Another bootstrapper is active; skipping duplicate load");
    else
      hen_log(ERROR, "[Boot] Could not acquire bootstrap lock: %s",
              strerror(errno));

    return 1;
  }

  const int64_t load_started = uptime_ms();

  clear_logs();
  set_logger(log_line);

  remove(DAEMON_READY_MARKER);
  remove(SHELLUI_READY_MARKER);

  if (!remount_fs("/dev/ssd0.system_ex", "/system_ex") ||
      !remount_fs("/dev/ssd0.system", "/system")) {
    hen_log(ERROR,
            "[Boot] Could not remount /system_ex or /system: errno=%d (%s)",
            errno, strerror(errno));
    return 1;
  }

  bool replaced = stop_other_hens();

  block_updates();
  extract_assets();

  if (replaced)
    restart_shellui();

  if (!start_service(*service_for(ELFLDR))) {
    notify("ELF Loader handoff failed; load " DISPLAY_NAME " again");
    return 1;
  }

  if (!path_exists(SYS_TMP "kstuff_done")) {
    bool handled = true;

    if (!kernel_patched() && find_proc_by_name("kstuff.elf") <= 0) {
      load_kstuff();

      handled = find_proc_by_name("kstuff.elf") > 0 || kernel_patched();
    }

    if (handled)
      touch_file(SYS_TMP "kstuff_done");
    else
      hen_log(ERROR,
              "[Boot] kstuff-ng did not start; the next load tries again");
  } else {
    hen_log(INFO, "[Boot] kstuff was handled by an earlier load; skipping it");
  }

  for (const service_definition &service : service_payloads)
    if (service.id != ELFLDR)
      start_service(service);

  stop_previous_daemon();

  if (!run_payload(NAME " Daemon", PORT, ASSETS_DIR "daemon.elf",
                   daemon_elf_start, daemon_elf_size)) {
    hen_log(ERROR, "[Boot] The loader refused the daemon");
    notify("Failed to load daemon— halting...");
    return 1;
  }

  const int64_t daemon_sent = uptime_ms();
  bool daemon_seen = false;

  hen_log(DEBUG,
          "[Boot] Daemon handed off %lld ms into the load; waiting for "
          "its ready marker",
          (long long)(daemon_sent - load_started));

  for (unsigned tick = 0;
       !path_exists(DAEMON_READY_MARKER) && !path_exists(SHELLUI_READY_MARKER);
       ++tick) {
    if (tick % 10 == 9) {
      const bool alive = find_proc_by_name(NAME " Daemon") > 0;

      daemon_seen |= alive;

      if (!alive && (daemon_seen || uptime_ms() - daemon_sent > 30000)) {
        hen_log(ERROR, "[Boot] The daemon %s before it was ready",
                daemon_seen ? "exited" : "never started");
        notify("The daemon did not start— load " NAME " again");

        return 1;
      }
    }

    usleep(100000);
  }

  hen_log(INFO, "[Boot] %s is ready, it took %.1f seconds", NAME,
          (uptime_ms() - load_started) / 1000.0);

  return 0;
}

#endif
