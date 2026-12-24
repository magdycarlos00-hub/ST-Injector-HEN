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

#include "globals.h"
#include "ipc.h"
#include "log.h"
#include "system.h"
#include "system_includes.h"
#include "xml.h"

#include <filesystem>

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "overlay.h"
#include "toolbox_internal.h"

#ifdef __PROSPERO__
std::vector<pkg_file_ident> pkg_files;
std::vector<pkg_file_ident> pkg_queue_rows;
#endif

namespace {
std::string file_name(const std::string &path) {
  std::string name = path.substr(path.find_last_of('/') + 1);

  return name.empty() ? path : name;
}

std::string human_size(size_t bytes) {
  if (bytes == (size_t)-1 || bytes == 0)
    return "";

  static const char *units[] = {"B", "KB", "MB", "GB", "TB"};

  double value = (double)bytes;
  int unit = 0;

  while (value >= 1024.0 && unit < 4) {
    value /= 1024.0;
    unit++;
  }

  char out[32];

  snprintf(out, sizeof(out), unit > 1 ? "%.1f %s" : "%.0f %s", value,
           units[unit]);

  return out;
}

#ifdef __PROSPERO__

namespace fs = std::filesystem;

std::vector<fs::path> find_files(const char *dir,
                                 std::initializer_list<const char *> exts,
                                 const char *tag) {
  std::vector<fs::path> files;

  std::error_code ec;

  if (!fs::exists(dir, ec)) {
    hen_log(ERROR, "[%s] Error accessing %s: %s", tag, dir,
            ec.message().c_str());
    return files;
  }

  auto consider = [&](const fs::directory_entry &entry) {
    std::error_code type_ec;

    if (!entry.is_regular_file(type_ec))
      return;

    std::string ext = entry.path().extension().string();

    for (const char *want : exts) {
      if (ext == want) {
        files.push_back(entry.path());
        return;
      }
    }
  };

  auto failed = [&]() {
    if (ec)
      hen_log(ERROR, "[%s] Error iterating %s: %s", tag, dir,
              ec.message().c_str());

    return (bool)ec;
  };

  for (auto it = fs::directory_iterator(dir, ec);
       !failed() && it != fs::directory_iterator(); it.increment(ec))
    consider(*it);

  auto lower = [](std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return text;
  };

  std::sort(files.begin(), files.end(),
            [&](const fs::path &a, const fs::path &b) {
              return lower(a.string()) < lower(b.string());
            });

  return files;
}

#endif

struct QueueEntry {
  std::string state;
  std::string target;
  std::string message;
  unsigned percent = 0;
};

std::vector<QueueEntry> package_queue() {
  std::vector<QueueEntry> queue;

  for (const std::string &line : split_lines(daemon_list(LIST_QUEUE))) {
    std::vector<std::string> fields = split_fields(line, 4);

    if (fields.empty())
      continue;

    QueueEntry entry;

    entry.state = fields[0];
    entry.percent = (unsigned)strtoul(fields[1].c_str(), nullptr, 10);
    entry.target = fields[2];
    entry.message = fields[3];
    queue.push_back(entry);
  }

  return queue;
}

std::string package_status_text(const QueueEntry &entry) {
  std::string percent = std::to_string(entry.percent) + "%";

  if (entry.state == "installing")
    return "Installing " + percent;

  if (entry.state == "uploading")
    return "Uploading " + percent;

  if (entry.state == "waiting")
    return "Queued for install";

  if (entry.state == "paused")
    return entry.message.empty() ? "Paused" : entry.message;

  if (entry.state == "done")
    return entry.message.empty() ? "Installed" : entry.message;

  if (entry.state == "error")
    return entry.message.empty() ? "Install failed · press to retry"
                                 : entry.message;

  return "";
}

struct PackageFile {
  std::string path;
  size_t size;
  std::string title_id;
  std::string version;
  std::string title;
};

std::vector<PackageFile> package_files() {
  std::vector<PackageFile> files;

  for (const std::string &line : split_lines(daemon_list(LIST_PKGS))) {
    std::vector<std::string> fields = split_fields(line, 5);

    if (fields.empty())
      fields = split_fields(line, 2);

    if (fields.empty() || fields[0].empty())
      continue;

    fields.resize(5);
    files.push_back({fields[0],
                     (size_t)strtoull(fields[1].c_str(), nullptr, 10),
                     fields[2], fields[3], fields[4]});
  }

#ifdef __PROSPERO__
  if (files.empty())
    for (const fs::path &path : find_files(PKGS_DIR, {".pkg"}, "PKG"))
      files.push_back(
          {path.string(), fsize(path.string().c_str()), "", "", ""});
#endif

  return files;
}

std::string package_title(const PackageFile &file) {
  if (file.title.empty())
    return file_name(file.path);

  std::string text = file.title;

  if (!file.title_id.empty())
    text = "[" + file.title_id + "] " + text;

  return file.version.empty() ? text : text + " · " + file.version;
}

std::string package_summary(const PackageFile &file) {
  const std::string size = human_size(file.size);
  const std::string name =
      file.title.empty() ? parent_dir(file.path) : file_name(file.path);

  return size.empty() ? name : size + " · " + name;
}

std::string package_upload_hint() {
  std::string address = console_ip_address();

  return "Upload or add a link from a browser at http://" +
         (address.empty() ? std::string("this console") : address) + ":" +
         std::to_string(NEXHEN_PKG_PORT);
}

struct PackageSource {
  std::string key;
  std::string title;
  std::string root;
  const char *icon;
};

std::vector<PackageSource> package_sources() {
  std::vector<PackageSource> sources;

  for (const char *folder : {PKGS_DIR, DATA_DIR "pkgs"}) {
    std::string root = folder;

    while (root.size() > 1 && root.back() == '/')
      root.pop_back();

    sources.push_back(
        {sources.empty() ? "hen" : "data", display_dir(root), root, "folder"});
  }

  for (const char *family : {"usb", "ext"})
    for (int index = 0; index < 8; index++) {
      const std::string name = family + std::to_string(index);

      sources.push_back({name,
                         (*family == 'u' ? "USB " : "Extended Storage ") +
                             std::to_string(index),
                         "/mnt/" + name, *family == 'u' ? "usb" : "drive"});
    }

  return sources;
}

std::vector<PackageFile> source_files(const PackageSource &source,
                                      const std::vector<PackageFile> &files) {
  const std::string prefix = source.root + "/", own = PKGS_DIR;
  const bool outer = prefix.size() < own.size();
  std::vector<PackageFile> found;

  for (const PackageFile &file : files)
    if (!file.path.compare(0, prefix.size(), prefix) &&
        !(outer && !file.path.compare(0, own.size(), own)))
      found.push_back(file);

  return found;
}

std::string package_count(size_t count) {
  return std::to_string(count) + (count == 1 ? " package" : " packages");
}

void append_package_source(XMLDocument &doc, XMLElement *list,
                           const PackageSource &source) {
#ifdef __PROSPERO__
  pkg_files.clear();
#endif

  const std::vector<QueueEntry> queue = package_queue();
  const std::vector<PackageFile> files = source_files(source, package_files());
  size_t count = 0;

  if (!files.empty()) {
    const std::string what =
        package_count(files.size()) + " from " + display_dir(source.root);

    add_row(doc, list, "button", kPackageAllPrefix + source.key, "Install All",
            "Queues " + what, "download_all")
        ->SetAttribute("confirm", ("Queue " + what + "?").c_str());
    list->LastChildElement()->SetAttribute("confirm_phrase", kConfirmPhrase);
  }

  for (const PackageFile &file : files) {
    if (count >= kMaxRows)
      break;

    if (file.path.size() > 1023)
      continue;

    const std::string id = row_id(kPackagePrefix, file.path, count);
    std::string detail;

    for (const QueueEntry &entry : queue) {
      if (entry.target != file.path)
        continue;

      detail = package_status_text(entry);
      break;
    }

    if (detail.empty())
      detail = package_summary(file);

    add_row(doc, list, "button", id, package_title(file), detail, "pkg_file");

#ifdef __PROSPERO__
    pkg_files.push_back({id, file_name(file.path), file.path});
#endif

    count++;
  }

  if (!count)
    add_label(doc, list, "id_no_pkgs_label", "No packages here");
  else if (files.size() > count)
    add_label(doc, list, "id_more_pkgs_label",
              "Showing " + std::to_string(count) + " of " +
                  std::to_string(files.size()) +
                  " · Install All queues every one");
}
}

void append_packages(XMLDocument &doc, XMLElement *list) {
  const std::vector<PackageFile> files = package_files();
  size_t count = 0;

  for (const PackageSource &source : package_sources()) {
    const size_t found = source_files(source, files).size();

    if (!found)
      continue;

    std::string detail = package_count(found);

    if (source.title != display_dir(source.root))
      detail += " · " + source.root;

    XMLElement *row =
        add_row(doc, list, "link", kPackageSourcePrefix + source.key,
                source.title, detail, source.icon);

    row->SetAttribute("file",
                      (kPackageSourceFile + source.key + ".xml").c_str());
    row->SetAttribute("target_id", (kPackagePagePrefix + source.key).c_str());
    count++;
  }

  if (!count)
    add_label(doc, list, "id_no_pkgs_label", "No packages found on any drive");

  add_label(doc, list, "id_pkg_upload_hint", package_upload_hint());
}

bool package_failed(const std::string &target) {
  for (const QueueEntry &entry : package_queue())
    if (entry.target == target)
      return entry.state == "error";

  return false;
}

void append_queue(XMLDocument &doc, XMLElement *list) {
#ifdef __PROSPERO__
  pkg_queue_rows.clear();
#endif

  size_t count = 0;

  for (const QueueEntry &entry : package_queue()) {
    if (count >= kMaxRows)
      break;

    if (entry.target.empty() || entry.target.size() > 1023)
      continue;

    const std::string id = row_id(kQueuePrefix, entry.target, count);

    add_row(doc, list, "button", id, file_name(entry.target),
            package_status_text(entry), "download");

#ifdef __PROSPERO__
    pkg_queue_rows.push_back({id, file_name(entry.target), entry.target});
#endif

    count++;
  }

  if (!count) {
    add_label(doc, list, "id_no_queue_label", "No packages queued");
    return;
  }

  add_row(doc, list, "button", "id_clear_pkg_queue", "Clear Queue",
          "Removes every entry; one that is installing is cancelled", "trash")
      ->SetAttribute("confirm", "Remove every entry from the queue?");
  list->LastChildElement()->SetAttribute("confirm_phrase", kConfirmPhrase);
}

std::string package_source_key(const std::string &resource) {
  const std::string marker = std::string(".") + kPackageSourceFile;
  const size_t at = resource.rfind(marker);

  if (at == std::string::npos || !resource.ends_with(".xml"))
    return {};

  const size_t from = at + marker.size();
  const std::string key = resource.substr(from, resource.size() - from - 4);

  for (const PackageSource &source : package_sources())
    if (source.key == key)
      return key;

  return {};
}

std::string package_source_xml(const std::string &key) {
  for (const PackageSource &source : package_sources()) {
    if (source.key != key)
      continue;

    XMLDocument doc;
    XMLElement *list = begin_settings_doc(
        doc, (kPackagePagePrefix + key).c_str(), source.title);

    append_package_source(doc, list, source);

#ifdef __ORBIS__
    append_footer(doc, list);
#endif

    return print_settings_doc(doc);
  }

  return {};
}

std::string package_source_root(const std::string &id) {
  const size_t length = strlen(kPackageAllPrefix);

  if (id.compare(0, length, kPackageAllPrefix))
    return {};

  for (const PackageSource &source : package_sources())
    if (!id.compare(length, std::string::npos, source.key))
      return source.root;

  return {};
}

#ifdef __ORBIS__

std::string package_path(const std::string &id) {
  std::string path = decode_hex_id(id, kPackagePrefix);

  return !path.empty() && path[0] == '/' ? path : std::string();
}

std::string queue_target(const std::string &id) {
  return decode_hex_id(id, kQueuePrefix);
}

bool package_element_text(const std::string &id, std::string &text) {
  if (id == "id_pkg_upload_hint") {
    text = package_upload_hint();
    return true;
  }

  std::string target = package_path(id);
  const bool queue_row = target.empty();

  if (queue_row)
    target = queue_target(id);

  if (target.empty())
    return false;

  for (const QueueEntry &entry : package_queue()) {
    if (entry.target != target)
      continue;

    text = package_status_text(entry);
    break;
  }

  if (text.empty() && !queue_row)
    for (const PackageFile &file : package_files()) {
      if (file.path != target)
        continue;

      text = package_summary(file);
      break;
    }

  return true;
}

#endif
