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
#include "daemon.h"
#include "globals.h"
#include "log.h"
#include "payload.h"
#include "process.h"
#include "self.h"
#include "system.h"
#include "system_includes.h"

#include "plugins_internal.h"
#include <deque>
#include <memory>
#include <set>

using namespace plugin_detail;

static constexpr size_t plugin_limit = 64;
static constexpr long game_settle_seconds = 10;
static constexpr unsigned plugin_load_timeout_ms = 14000;

#ifdef __ORBIS__

static constexpr long drive_wait_seconds = 30;
static constexpr const char *game_prefix = "CUSA";

#endif

#ifdef __PROSPERO__

static constexpr const char *game_prefix = "";

#endif

static bool find_game(pid_t &pid, process_info &info) {
  if (pid <= 0) {
    info = front_app();
  } else {
    info = {};

    for (const process_info &process : proc_list())
      if (process.process_id == pid)
        info = process;
  }

  pid = info.process_id;
  return pid > 0 && info.tid.starts_with(game_prefix);
}

static bool plugin_extension(const std::string &name) {
  const std::string extension = file_extension(name);

  return extension == ".elf" || extension == ".prx" || extension == ".sprx" ||
         extension == ".self";
}

static bool raw_elf(const std::string &path, bool module) {
  MappedFile image(path, 0);

  return is_elf_header(image.data, image.size) &&
         elf_is_module(image.data, image.size) == module;
}

static bool elf_plugin(const std::string &path) { return raw_elf(path, false); }

static bool raw_module(const std::string &path) { return raw_elf(path, true); }

static bool usable_plugin(const std::string &path) {
  struct stat st {};

  return !stat(path.c_str(), &st) && S_ISREG(st.st_mode) && st.st_size > 0;
}

static std::string plugin_root() { return PLUGIN_DIR; }

static std::map<std::string, std::string> plugin_catalogue() {
  std::map<std::string, std::string> catalogue;

  mkdir(PLUGIN_DIR, 0777);

  std::vector<std::string> names;

  list_dir(PLUGIN_DIR, names);

  for (const std::string &name : names)
    if (plugin_extension(name) && usable_plugin(PLUGIN_DIR + name))
      catalogue[name] = PLUGIN_DIR + name;

  for (const std::string &path : found_plugins()) {
    const std::string name = base_name(path);

    if (!catalogue.count(name) && plugin_extension(name) && usable_plugin(path))
      catalogue[name] = path;
  }

  while (catalogue.size() > plugin_limit)
    catalogue.erase(std::prev(catalogue.end()));

  return catalogue;
}

static bool plugin_path(const std::string &input, std::string &path,
                        bool &elf) {
  if (input.empty() || input.size() >= 512 ||
      input.find('\0') != std::string::npos)
    return false;

  const std::map<std::string, std::string> catalogue = plugin_catalogue();

  if (input.front() != '/') {
    const auto known = catalogue.find(input);

    if (known == catalogue.end())
      return false;

    path = known->second;
  } else {
    path = input;
  }

  if (path.size() >= 512 || !plugin_extension(path) || !usable_plugin(path))
    return false;

  elf = elf_plugin(path);

  return true;
}

static bool sandbox_reaches(const std::string &path) {
  if (path.starts_with("/user/data/") || path.starts_with("/data/"))
    return true;

  for (const char *drive : external_mount_sources)
    if (path.starts_with(drive) && path[strlen(drive)] == '/')
      return true;

  return false;
}

static std::string load_path(const std::string &path, bool elf) {
  return elf || (sandbox_reaches(path) && !raw_module(path))
             ? path
             : plugin_root() + ".staged/" + base_name(path);
}

static bool stage_plugin(const std::string &source, const std::string &target) {
  if (source == target)
    return true;

  MappedFile image(source, 0);

  if (!image.data)
    return false;

  std::vector<uint8_t> wrapped;
  const uint8_t *data = image.data;
  size_t size = image.size;

  if (is_elf_header(data, size) && elf_is_module(data, size)) {
    if (!elf_to_fself(data, size, wrapped)) {
      hen_log(FAIL,
              "[Plugin] %s is an unsigned module that could not be "
              "wrapped as a SELF",
              source.c_str());
      return false;
    }

    data = wrapped.data();
    size = wrapped.size();
  }

  {
    MappedFile staged(target, 0);

    if (staged.data && staged.size == size && !memcmp(staged.data, data, size))
      return true;
  }

  mkdir((plugin_root() + ".staged").c_str(), 0777);

  bool copied = write_asset(target.c_str(), data, size);

  hen_log(copied ? PASS : FAIL, "[Plugin] %s %s to %s: %s", source.c_str(),
          wrapped.empty() ? "copied" : "signed and copied", target.c_str(),
          copied ? "ok" : "failed");

  return copied;
}

#ifdef __ORBIS__

static constexpr const char *elf_failure =
    "The plugin could not be loaded; see daemon log";

static std::mutex elf_mutex;
static std::map<std::string, process_info> injected_elfs;

#endif

#ifdef __PROSPERO__

static constexpr const char *elf_failure = "The plugin could not be loaded";

#endif

static std::string sandbox_view(const std::string &path) {
  static const char *const hosts[] = {"/user/data/", "/data/"};

  for (const char *host : hosts)
    if (path.starts_with(host))
      return "/data/" + path.substr(strlen(host));

  return path;
}

static bool game_plugin_loaded(const process_info &process,
                               const std::string &path, bool elf) {
#ifdef __ORBIS__
  if (elf) {
    std::lock_guard<std::mutex> lock(elf_mutex);
    const auto known = injected_elfs.find(path);

    return known != injected_elfs.end() &&
           same_instance(known->second, process);
  }
#endif

  return !elf && plugin_loaded(process.process_id, path.c_str());
}

static bool inject_game_elf(const process_info &process,
                            const std::string &path) {
  MappedFile image(path, 0);

  if (!image.data ||
      !inject_elf(process.process_id, image.data, image.size, false)) {
    hen_log(ERROR, "[Plugins] ELF plugin %s was not injected into %s (PID %d)",
            path.c_str(), process.tid.c_str(), (int)process.process_id);
    return false;
  }

  hen_log(PASS, "[Plugins] ELF plugin %s injected into %s (PID %d)",
          path.c_str(), process.tid.c_str(), (int)process.process_id);

#ifdef __ORBIS__
  std::lock_guard<std::mutex> lock(elf_mutex);

  injected_elfs[path] = process;
#endif

  return true;
}

static const char *plugin_error(PluginFailure failure, bool enabled) {
  switch (failure) {
  case PluginFailure::BadPath:
    return "Invalid plugin path";
  case PluginFailure::NoLoader:
    return "Target module-loader export is unavailable";
  case PluginFailure::NoThread:
    return "Could not start the plugin loader thread";
  case PluginFailure::TimedOut:
    return "Plugin operation timed out; see daemon log";
  case PluginFailure::Rejected:
    return enabled ? "Module load failed; see daemon log"
                   : "Module stop failed; see daemon log";
  case PluginFailure::None:
    break;
  }

  return "";
}

void log_plugin_call(const char *action, const std::string &path, pid_t pid,
                     const PluginCall &call) {
  hen_log(call.done ? PASS : FAIL,
          "[Plugins] %s %s in PID %d: %s, plugin entry %s (%d)%s%s", action,
          path.c_str(), pid, call.done ? "done" : "failed",
          call.entered ? "ran" : "not run", call.result,
          call.failure == PluginFailure::None ? "" : ", ",
          plugin_error(call.failure, !strcmp(action, "load")));
}

namespace plugin_detail {

bool settle_game(const process_info &game) {
  const process_info now = refreshed(game);

  if (now.process_id <= 0) {
    int status = 0;
    const bool collected =
        waitpid(game.process_id, &status, WNOHANG) == game.process_id;

    hen_log(WARN, "[Plugins] PID %d left the process list during the call%s",
            game.process_id, collected ? " and was collected" : "");

    return false;
  }

  if ((now.flags & P_TRACED) && pt_detach(now.process_id, 0))
    hen_log(WARN, "[Plugins] PID %d is still traced: %s", now.process_id,
            strerror(errno));

  const process_info after = refreshed(game);

  if (after.process_id > 0 && !(after.flags & P_TRACED) &&
      (after.state == SSTOP || (after.flags & P_STOPPED))) {
    hen_log(WARN,
            "[Plugins] PID %d was left stopped after the call; resuming it",
            after.process_id);
    kill(after.process_id, SIGCONT);
  }

  return true;
}

}

void make_plugin_executable(const std::string &path) {
  struct stat info;

  if (stat(path.c_str(), &info) || !S_ISREG(info.st_mode) ||
      (info.st_mode & 0111) == 0111)
    return;

  if (chmod(path.c_str(), (info.st_mode & 07777) | 0111))
    hen_log(WARN,
            "[Plugins] %s has mode %04o and cannot be made executable: %s",
            path.c_str(), (unsigned)(info.st_mode & 07777), strerror(errno));
  else
    hen_log(INFO,
            "[Plugins] %s had mode %04o; added the execute bits the "
            "system needs to load it",
            path.c_str(), (unsigned)(info.st_mode & 07777));
}

static std::string plugin_header_text(const std::string &path) {
  MappedFile image(path, 0);

  if (!image.data)
    return "unreadable";

  char text[320];
  int length = snprintf(text, sizeof(text), "%zu bytes, sha256 %s, begins",
                        image.size, sha256_hex(image.data, image.size).c_str());

  for (size_t i = 0; i < 16 && i < image.size; i++)
    length +=
        snprintf(text + length, sizeof(text) - length, " %02x", image.data[i]);

  static const uint8_t magic[] = {0x7f, 'E', 'L', 'F'};
  const uint8_t *begin = image.data;
  const uint8_t *end = begin + std::min<size_t>(image.size, 0x1000);
  const uint8_t *elf = std::search(begin, end, magic, magic + sizeof(magic));

  if (end - elf >= 18)
    snprintf(text + length, sizeof(text) - length,
             ", ELF header at +0x%zx, type 0x%04x", (size_t)(elf - begin),
             elf[16] | (elf[17] << 8));
  else
    snprintf(text + length, sizeof(text) - length,
             ", no ELF header in the first 4 KiB");

  return text;
}

static bool plain_elf_file(const std::string &path) {
  static const uint8_t magic[] = {0x7f, 'E', 'L', 'F'};

  MappedFile image(path, 0);

  return image.data && image.size >= sizeof(magic) &&
         !memcmp(image.data, magic, sizeof(magic));
}

static bool switch_game_plugin(const process_info &process,
                               const std::string &path, bool elf, bool enabled,
                               std::string &message) {
  static std::mutex switching;
  std::lock_guard<std::mutex> lock(switching);

  if (elf) {
    if (!enabled) {
      message = "ELF plugins stay loaded until the game closes";
      return false;
    }

    bool loaded = game_plugin_loaded(process, path, elf) ||
                  inject_game_elf(process, path);

    message = loaded ? "1" : elf_failure;

    return loaded;
  }

  if (enabled) {
    if (game_plugin_loaded(process, path, elf)) {
      message = "1";
      return true;
    }

    make_plugin_executable(path);

    const std::string inside = sandbox_view(path);
    const PluginCall call =
        load_plugin(process.process_id, inside.c_str(), plugin_load_timeout_ms);

    log_plugin_call("load", inside, process.process_id, call);
    message = call.done ? "1" : plugin_error(call.failure, true);

    if (!call.done) {
      if (call.failure == PluginFailure::Rejected) {
        hen_log(ERROR, "[Plugins] %s rejected with 0x%08x: %s", inside.c_str(),
                (unsigned)call.result, plugin_header_text(path).c_str());

        if (call.result == (int)0x80020008 && plain_elf_file(path))
          message = "The file is a plain ELF, not a signed SELF; use the "
                    "original plugin file";
      }

      if (!settle_game(process))
        message = "The game closed while the plugin was loading";
    }

    return call.done;
  }

  const PluginCall call = unload_plugin(process.process_id, path.c_str());

  log_plugin_call("unload", path, process.process_id, call);
  message = call.done ? "0" : plugin_error(call.failure, false);

  if (!settle_game(process))
    message = "The game closed while the plugin was unloading";

  return call.done;
}

struct installed_title {
  std::string id;
  std::string name;
};

static std::string json_text(const std::string &json, const char *key) {
  const std::string quoted = std::string("\"") + key + "\"";
  size_t at = json.find(quoted);
  size_t colon = at == std::string::npos ? at : json.find(':', at);
  size_t open = colon == std::string::npos ? colon : json.find('"', colon);
  size_t close = open == std::string::npos ? open : json.find('"', open + 1);

  return close == std::string::npos ? ""
                                    : json.substr(open + 1, close - open - 1);
}

static std::string json_title(const std::string &json) {
  const std::string language = json_text(json, "defaultLanguage");
  const std::string key = "\"" + language + "\"";

  for (size_t at = language.empty() ? std::string::npos : json.find(key);
       at != std::string::npos; at = json.find(key, at + key.size())) {
    size_t next = json.find_first_not_of(" \t\r\n", at + key.size());

    if (next == std::string::npos || json[next] != ':')
      continue;

    next = json.find_first_not_of(" \t\r\n", next + 1);

    if (next == std::string::npos || json[next] != '{')
      continue;

    const size_t end = json.find('}', next);
    const std::string name =
        json_text(json.substr(next, end == std::string::npos ? std::string::npos
                                                             : end - next + 1),
                  "titleName");

    if (!name.empty())
      return name;
  }

  return json_text(json, "titleName");
}

static const std::vector<installed_title> &installed_titles() {
  static constexpr const char *root = "/system_data/priv/appmeta/";
  static constexpr size_t title_limit = 300;
  static std::vector<installed_title> cache;
  static time_t stamp = -1;

  struct stat st {};

  if (stat(root, &st)) {
    cache.clear();
    return cache;
  }

  if (st.st_mtime == stamp)
    return cache;

  stamp = st.st_mtime;
  cache.clear();

  std::vector<std::string> ids;

  list_dir(root, ids);

  for (const std::string &id : ids) {
    if (!valid_title_id(id) || id.starts_with("NPXS") ||
        !id.starts_with(game_prefix))
      continue;

    const std::string meta = root + id + "/";
    std::string name = sfo_text(read_text_file(meta + "param.sfo"), "TITLE");

    if (name.empty())
      name = json_title(read_text_file(meta + "param.json"));

    for (char &c : name)
      if ((unsigned char)c < 32)
        c = ' ';

    name = clean_utf8(name, 80);

    cache.push_back({id, name});
  }

  std::sort(cache.begin(), cache.end(),
            [](const installed_title &a, const installed_title &b) {
              return a.id < b.id;
            });

  if (cache.size() > title_limit)
    cache.resize(title_limit);

  return cache;
}

std::string list_plugins() {
  mkdir(PLUGIN_DIR, 0777);

  tinyxml2::XMLDocument doc;
  auto *root = doc.NewElement("plugins");

  doc.InsertEndChild(root);

  pid_t pid = -1;
  process_info game;
  bool open = find_game(pid, game);

  root->SetAttribute("pid", open ? pid : -1);
  root->SetAttribute("title_id", open ? game.tid.c_str() : "");

  const std::vector<plugin_binding> bindings = plugin_bindings();

  for (const auto &[name, found] : plugin_catalogue()) {
    const std::string &path = found;
    const bool elf = elf_plugin(path);
    bool loaded = open && game_plugin_loaded(game, load_path(path, elf), elf);
    bool every = false;
    std::string titles;

    for (const std::string &title :
         plugin_auto_titles(plugin_for(bindings, name))) {
      if (title == kPluginEveryTitle)
        every = true;
      else
        titles += (titles.empty() ? "" : ",") + title;
    }

    auto *item = doc.NewElement("plugin");

    item->SetAttribute("name", name.c_str());
    item->SetAttribute("path", found.c_str());
    item->SetAttribute("loaded", loaded);
    item->SetAttribute("elf", elf);
    item->SetAttribute("auto_all", every);
    item->SetAttribute("auto_titles", titles.c_str());
    root->InsertEndChild(item);
  }

  for (const installed_title &title : installed_titles()) {
    auto *item = doc.NewElement("title");

    item->SetAttribute("id", title.id.c_str());
    item->SetAttribute("name", title.name.c_str());
    root->InsertEndChild(item);
  }

  tinyxml2::XMLPrinter printer;

  doc.Print(&printer);

  return printer.CStr();
}

bool set_plugin(pid_t pid, const std::string &input, bool enabled,
                std::string &message) {
  process_info game;

  if (!find_game(pid, game)) {
    message = "Open a game before loading plugins";
    return false;
  }

  std::string path;
  bool elf;

  if (!plugin_path(input, path, elf)) {
    message = "Plugin not found";
    return false;
  }

  const std::string target = load_path(path, elf);

  if (enabled && !stage_plugin(path, target)) {
    message = "Cannot copy the plugin to where the game can load it";
    return false;
  }

  return switch_game_plugin(game, target, elf, enabled, message);
}

static void load_into_open_game(const std::string &name,
                                const std::string &scope) {
  pid_t pid = -1;
  process_info game;

  if (!find_game(pid, game) ||
      (scope != kPluginEveryTitle && scope != game.tid))
    return;

  if (time(nullptr) - game.start_seconds < game_settle_seconds) {
    hen_log(DEBUG,
            "[Plugins] %s started under %ld seconds ago; %s loads next time",
            game.tid.c_str(), game_settle_seconds, name.c_str());
    return;
  }

  if (!game_ready(game)) {
    hen_log(WARN, "[Plugins] %s is not ready for %s; it loads next time",
            game.tid.c_str(), name.c_str());
    return;
  }

  std::string message;

  if (!set_plugin(pid, name, true, message))
    hen_log(WARN,
            "[Plugins] Autoload switched on for %s but it did not load (%s)",
            name.c_str(), message.c_str());
}

bool set_plugin_rule(const std::string &name, const std::string &title,
                     bool enabled, std::string &message) {
  std::string scope = title;

  if (scope.empty()) {
    pid_t pid = -1;
    process_info game;

    if (!find_game(pid, game)) {
      message = "Open a game, or name a title ID or DEFAULT";
      return false;
    }

    scope = game.tid;
  }

  std::string path;
  bool elf;

  if (name.find('/') != std::string::npos ||
      (enabled && !plugin_path(name, path, elf))) {
    message = "Plugin not found";
    return false;
  }

  std::string target;

  if (enabled) {
    target = load_path(path, elf);

    if (!stage_plugin(path, target)) {
      message = "Cannot copy the plugin to where the game can load it";
      return false;
    }

#ifdef __PROSPERO__
    target = sandbox_view(target);
#endif
  }

  if (!set_plugin_auto(name, scope, enabled, target)) {
    message = "Expected DEFAULT or a title ID, and a writable plugins.ini";
    return false;
  }

  message = enabled ? "1" : "0";

  if (enabled)
    load_into_open_game(name, scope);

  return true;
}

#ifdef __ORBIS__

void autoload_plugins() {
  static process_info watched;
  static bool handled = false;

  pid_t pid = -1;
  process_info game;

  if (!find_game(pid, game)) {
    watched = {};
    handled = false;
    return;
  }

  if (!same_instance(watched, game)) {
    watched = game;
    handled = false;
    hen_log(INFO, "[Plugins] Watching %s (PID %d) for plugin autoload",
            game.tid.c_str(), (int)game.process_id);
  }

  if (handled || time(nullptr) - game.start_seconds < game_settle_seconds ||
      !game_ready(game))
    return;

  if (config_enabled("mounts.external") && !drives_settled()) {
    if (time(nullptr) - game.start_seconds < drive_wait_seconds)
      return;

    hen_log(WARN,
            "[Plugins] Drive mounts did not finish for %s; loading the "
            "plugins anyway",
            game.tid.c_str());
  }

  handled = true;

  int flagged = 0;
  int loaded = 0;

  for (const plugin_binding &binding : plugin_bindings()) {
    if (!plugin_auto(&binding, game.tid))
      continue;

    if (!game_ready(refreshed(game))) {
      hen_log(ERROR,
              "[Plugins] %s is no longer ready, leaving the remaining "
              "plugin(s) unloaded",
              game.tid.c_str());
      break;
    }

    flagged++;

    std::string message;
    bool ok = set_plugin(pid, binding.path, true, message);

    if (!ok)
      hen_log(WARN, "[Plugins] Autoload %s into %s failed: %s",
              binding.path.c_str(), game.tid.c_str(), message.c_str());

    if (ok)
      loaded++;
  }

  if (flagged)
    hen_log(INFO, "[Plugins] %d of %d flagged plugin(s) loaded into %s", loaded,
            flagged, game.tid.c_str());
}

#endif
