/*
Copyright (C) 2026 ST Injector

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
#include <sys/statvfs.h>

namespace {
bool starts_with(const std::string &value, const char *prefix) {
  return value.rfind(prefix, 0) == 0;
}

bool ends_with(const std::string &value, const char *suffix) {
  const size_t n = strlen(suffix);

  return value.size() >= n &&
         value.compare(value.size() - n, n, suffix) == 0;
}

void stat_fs(const char *path, uint64_t &total, uint64_t &avail) {
  struct statvfs st {};

  if (statvfs(path, &st) != 0)
    return;

  const uint64_t block = (uint64_t)(st.f_frsize ? st.f_frsize : st.f_bsize);

  total = (uint64_t)st.f_blocks * block;
  avail = (uint64_t)st.f_bavail * block;
}

void scan_temp_dir(const char *dir_path, bool match_tmp_prefix,
                   bool match_old_log, size_t &count, uint64_t &bytes,
                   bool unlink_files) {
  DIR *dir = opendir(dir_path);

  if (!dir)
    return;

  while (struct dirent *entry = readdir(dir)) {
    const std::string name = entry->d_name;

    if (name == "." || name == "..")
      continue;

    bool target = false;

    if (match_tmp_prefix &&
        (starts_with(name, "tmp_") || ends_with(name, ".tmp")))
      target = true;

    if (match_old_log && ends_with(name, ".old"))
      target = true;

    if (!target)
      continue;

    const std::string full = std::string(dir_path) + "/" + name;
    struct stat st {};

    if (lstat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
      continue;

    const uint64_t size = st.st_size > 0 ? (uint64_t)st.st_size : 0;

    if (unlink_files) {
      if (unlink(full.c_str()) == 0) {
        ++count;
        bytes += size;
      }
    } else {
      ++count;
      bytes += size;
    }
  }

  closedir(dir);
}

std::string format_gb(uint64_t bytes) {
  char buf[32];

  snprintf(buf, sizeof(buf), "%.2f GB", (double)bytes / 1000000000.0);

  return buf;
}

bool copy_file_atomic(const char *src, const char *dst, uint64_t &copied,
                      std::string &error) {
  FILE *in = fopen(src, "rb");

  if (!in) {
    error = std::string("Cannot open ") + src + ": " + strerror(errno);
    return false;
  }

  const std::string temp = std::string(dst) + ".tmp";
  FILE *out = fopen(temp.c_str(), "wb");

  if (!out) {
    fclose(in);
    error = std::string("Cannot create ") + temp + ": " + strerror(errno);
    return false;
  }

  char buffer[65536];
  size_t got;
  uint64_t total = 0;
  bool ok = true;

  while ((got = fread(buffer, 1, sizeof(buffer), in)) > 0) {
    if (fwrite(buffer, 1, got, out) != got) {
      ok = false;
      error = std::string("Write error: ") + strerror(errno);
      break;
    }

    total += got;
  }

  if (ok && ferror(in)) {
    ok = false;
    error = std::string("Read error: ") + strerror(errno);
  }

  if (fclose(out) != 0 && ok) {
    ok = false;
    error = std::string("Flush failed: ") + strerror(errno);
  }

  fclose(in);

  if (!ok || rename(temp.c_str(), dst) != 0) {
    if (ok)
      error = std::string("Rename failed: ") + strerror(errno);

    unlink(temp.c_str());
    return false;
  }

  copied = total;
  return true;
}
} // namespace

StorageReport collect_storage_report() {
  StorageReport r;

  stat_fs("/user", r.user_total, r.user_free);
  stat_fs("/data", r.data_total, r.data_free);

  scan_temp_dir("/data", true, false, r.tmp_files, r.tmp_bytes, false);
  scan_temp_dir(HEN_DIRECTORY "logs", false, true, r.log_files, r.tmp_bytes,
                false);

  const std::string db_bak = HEN_DIRECTORY "backups/app.db";
  struct stat st {};

  if (stat(db_bak.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
    r.has_db_backup = true;
    r.db_backup_size = st.st_size > 0 ? (uint64_t)st.st_size : 0;
  }

  return r;
}

std::string tools_storage_summary() {
  const StorageReport r = collect_storage_report();

  return "/user free: " + format_gb(r.user_free) + " / " +
         format_gb(r.user_total) + " | Temp items: " +
         std::to_string(r.tmp_files + r.log_files);
}

bool cleanup_storage(std::string &summary, uint64_t *freed_bytes,
                     size_t *removed_count) {
  size_t count = 0;
  uint64_t bytes = 0;

  scan_temp_dir("/data", true, false, count, bytes, true);
  scan_temp_dir(HEN_DIRECTORY "logs", false, true, count, bytes, true);

  if (freed_bytes)
    *freed_bytes = bytes;

  if (removed_count)
    *removed_count = count;

  char msg[128];

  snprintf(msg, sizeof(msg), "Cleaned %zu item(s) (%.2f MB freed)", count,
           (double)bytes / (1024.0 * 1024.0));
  summary = msg;
  hen_log(INFO, "[Tools] %s", summary.c_str());
  notify("%s", summary.c_str());

  return true;
}

bool backup_app_db(std::string &summary) {
  mkdir(HEN_DIRECTORY, 0777);
  mkdir(HEN_DIRECTORY "backups", 0777);

  uint64_t copied = 0;
  std::string error;
  const char *src = "/system_data/priv/mms/app.db";
  const std::string dst = std::string(HEN_DIRECTORY) + "backups/app.db";

  if (!copy_file_atomic(src, dst.c_str(), copied, error)) {
    summary = error;
    hen_log(ERROR, "[Tools] app.db backup failed: %s", error.c_str());
    notify("app.db backup failed");
    return false;
  }

  uint64_t addcont_bytes = 0;
  std::string addcont_err;
  if (path_exists("/system_data/priv/mms/addcont.db"))
    copy_file_atomic("/system_data/priv/mms/addcont.db",
                     (std::string(HEN_DIRECTORY) + "backups/addcont.db")
                         .c_str(),
                     addcont_bytes, addcont_err);
  (void)addcont_bytes;

  char msg[128];

  snprintf(msg, sizeof(msg), "Saved app.db backup (%.2f MB)",
           (double)copied / (1024.0 * 1024.0));
  summary = msg;
  hen_log(INFO, "[Tools] %s -> %s", summary.c_str(), dst.c_str());
  notify("%s", summary.c_str());

  return true;
}

bool tools_revive_services(std::string &summary) {
#ifdef __ORBIS__
  const bool ok = revive_services();

  summary = ok ? "All enabled services healthy"
               : "One or more services restarted with issues";
  notify("%s", summary.c_str());
  return ok;
#else
  summary = "Services are managed inline on this platform";
  return true;
#endif
}
