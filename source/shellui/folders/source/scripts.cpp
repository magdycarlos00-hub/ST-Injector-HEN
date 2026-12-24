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
#include "system_includes.h"

#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "nav_patch.h"
#include "shellui_hooks.h"
#include "utilities.h"

#include <atomic>
#include <mutex>

#ifdef __PROSPERO__

#include "patch_rev.h"

extern "C" {
extern const char _binary_capture_js_start[];
extern const char _binary_capture_js_end[];
extern const char _binary_core_js_start[];
extern const char _binary_core_js_end[];
extern const char _binary_home_js_start[];
extern const char _binary_home_js_end[];
extern const char _binary_library_js_start[];
extern const char _binary_library_js_end[];
}

namespace {
#define EMBEDDED_SCRIPT(name)                                                  \
  std::string(_binary_##name##_js_start, _binary_##name##_js_end)

constexpr char kExecutorNamespace[] = "ReactNative.JavaScriptCore.Executor";
constexpr char kLogTag[] = "[nexHEN]";
constexpr char kFoldersReady[] = "[nexHEN] folders tile list patched";
constexpr char kFolderOptions[] = "[nexHEN] folders options ";
constexpr char kFoldersSync[] = "[nexHEN] folders sync ";
constexpr char kFoldersSort[] = "[nexHEN] folders sort ";
constexpr char kFoldersSpaces[] = "[nexHEN] folders spaces ";
constexpr char kFoldersClose[] = "[nexHEN] folders close game";
constexpr char kSearchPoll[] = "[nexHEN] folders search poll ";
constexpr char kSearchOpen[] = "[nexHEN] folders search ";
constexpr size_t kMaxReport = 600;
constexpr size_t kMaxLibraryApps = 4;

void (*RunScript_orig)(MonoObject *executor, MonoObject *bundle) = nullptr;
void (*ConsoleLog_orig)(MonoString *message, int level, void *error,
                        void *userarg) = nullptr;

std::atomic<bool> folders_active = false;
std::mutex sort_lock;
std::string folder_sort;

std::string sort_global() {
  std::lock_guard<std::mutex> guard(sort_lock);

  return std::string(kScriptGlobal) + ".__nexhenFolderSort = \"" + folder_sort +
         "\";\n";
}

void remember_sort(const std::string &key) {
  if (key.size() > 64)
    return;

  for (char c : key)
    if (!isalnum((unsigned char)c) && c != '_' && c != '|')
      return;

  std::lock_guard<std::mutex> guard(sort_lock);

  folder_sort = key;
}

struct ScriptApp {
  unsigned instance;
  uint32_t executor;
  bool home;
};

std::mutex apps_lock;
std::vector<ScriptApp> script_apps;
unsigned last_instance = 0;

constexpr const char *handle_file = SYS_TMP "shellui_gchandles.txt";
std::atomic<bool> apps_adopted{false};

void save_handles() {
  FILE *file = fopen(handle_file, "w");

  if (!file)
    return;

  fprintf(file, "%d %s\n", (int)getpid(), NEXHEN_PATCH_REV);

  for (const ScriptApp &app : script_apps)
    fprintf(file, "%u %u %d\n", app.instance, app.executor, app.home ? 1 : 0);

  fclose(file);
}

void adopt_or_release_apps() {
  FILE *file = fopen(handle_file, "r");

  if (!file) {
    hen_log(INFO, "[Folders] No app handles were saved by an earlier load");
    return;
  }

  int pid = 0;
  char revision[64] = {};
  std::vector<ScriptApp> found;

  if (fscanf(file, "%d %63s", &pid, revision) == 2 && pid == (int)getpid()) {
    unsigned instance = 0, handle = 0;
    int home = 0;

    while (fscanf(file, "%u %u %d", &instance, &handle, &home) == 3)
      found.push_back({instance, handle, home != 0});
  }

  fclose(file);

  bool has_home = false;

  for (const ScriptApp &app : found)
    has_home = has_home || app.home;

  hen_log(INFO,
          "[Folders] Saved handles: pid %d (ours %d), revision %s (ours %s), "
          "%lu app(s), home screen %s",
          pid, (int)getpid(), revision, NEXHEN_PATCH_REV,
          (unsigned long)found.size(), has_home ? "listed" : "not listed");

  if (has_home && !strcmp(revision, NEXHEN_PATCH_REV)) {
    std::lock_guard<std::mutex> guard(apps_lock);

    script_apps = found;

    for (const ScriptApp &app : found)
      last_instance = std::max(last_instance, app.instance);

    apps_adopted = true;
    hen_log(INFO, "[Folders] Adopted %lu running app(s) from the earlier load",
            (unsigned long)found.size());

    return;
  }

  for (const ScriptApp &app : found)
    mono_gchandle_free(app.executor);

  hen_log(INFO, "[Folders] Released %lu handle(s) from the earlier load",
          (unsigned long)found.size());
  remove(handle_file);
}

std::string string_property(MonoObject *instance, const char *name) {
  MonoClass *klass = instance ? find_property_class(instance, name) : nullptr;

  if (!klass)
    return {};

  return Mono_to_String(Get_Property<MonoString *>(klass, instance, name));
}

bool run_script(MonoObject *executor, const std::string &app, const char *label,
                const char *script, const char *url) {
  MonoClass *klass = mono_object_get_class(executor);
  MonoMethod *eval = find_method(klass, "EvalScript", 2);

  if (!eval)
    eval = find_method(klass, "EvalScript", 3);

  if (!eval) {
    hen_log(FAIL, "[RNPS] %s has no EvalScript for the %s script", app.c_str(),
            label);
    return false;
  }

  MonoRoot source((MonoObject *)mono_string_new(Root_Domain, script));
  MonoRoot address((MonoObject *)mono_string_new(Root_Domain, url));
  bool module = false;
  void *args[] = {source.get(), address.get(), &module};
  MonoObject *exception = nullptr;

  mono_runtime_invoke(eval, executor, args, &exception);

  if (!exception) {
    hen_log(INFO, "[RNPS] %s script ran in %s (%lu bytes)", label, app.c_str(),
            (unsigned long)strlen(script));
    return true;
  }

  MonoRoot held(exception);
  MonoObject *inner = nullptr;
  std::string text = Mono_to_String(mono_object_to_string(exception, &inner));

  if (inner || text.empty())
    text = "no exception text";

  if (text.size() > kMaxReport)
    text.resize(kMaxReport);

  hen_log(ERROR, "[RNPS] %s script failed in %s: %s", label, app.c_str(),
          text.c_str());

  return false;
}

std::string register_app(MonoObject *executor, bool home) {
  std::lock_guard<std::mutex> guard(apps_lock);
  size_t libraries = 0, dropped = 0;

  for (const ScriptApp &app : script_apps)
    libraries += !app.home;

  for (auto it = script_apps.begin(); it != script_apps.end();) {
    bool drop = home ? it->home : !it->home && libraries >= kMaxLibraryApps;

    if (!drop) {
      ++it;
      continue;
    }

    libraries -= !it->home;
    dropped++;
    mono_gchandle_free(it->executor);
    it = script_apps.erase(it);
  }

  script_apps.push_back(
      {++last_instance, mono_gchandle_new(executor, 0), home});
  save_handles();
  hen_log(INFO,
          "[Folders] The %s is instance %u; %lu app(s) tracked, %lu older "
          "one(s) dropped",
          home ? "home screen" : "library", last_instance,
          (unsigned long)script_apps.size(), (unsigned long)dropped);

  return std::string(kScriptGlobal) +
         ".__nexhenInstance = " + std::to_string(last_instance) + ";\n";
}

bool folder_app_bundle(const std::string &path) {
  return path.find("/" LIBRARY_TITLE_ID "/") != std::string::npos ||
         path.find("/" HOMEUI_TITLE_ID "/") != std::string::npos;
}

void run_script_detour(MonoObject *executor, MonoObject *bundle) {
  if (executor && bundle) {
    std::string target = string_property(bundle, "BundlePath");

    if (folder_app_bundle(target))
      run_script(executor, target, "Require capture",
                 EMBEDDED_SCRIPT(capture).c_str(), "nexhen://capture.js");
  }

  RunScript_orig(executor, bundle);

  if (!executor)
    return;

  std::string name = string_property(executor, "Name");
  std::string path = string_property(bundle, "BundlePath");
  std::string app = name.empty() ? path : name;

  hen_log(INFO, "[Folders] Bundle %s ran in %s: %s",
          path.empty() ? "<no path>" : path.c_str(),
          name.empty() ? "<unnamed>" : name.c_str(),
          path.find("/" LIBRARY_TITLE_ID "/") != std::string::npos
              ? "the library, adding the folder list"
          : path.find("/" HOMEUI_TITLE_ID "/") != std::string::npos
              ? "the home screen, adding folders"
              : "not a folder app");

  if (path.find("/" LIBRARY_TITLE_ID "/") != std::string::npos) {
    std::string script = register_app(executor, false) + home_folders_data() +
                         sort_global() + EMBEDDED_SCRIPT(core) +
                         EMBEDDED_SCRIPT(library);

    run_script(executor, app, "Library folder", script.c_str(),
               "nexhen://library_folder.js");

    return;
  }

  if (path.find("/" HOMEUI_TITLE_ID "/") == std::string::npos)
    return;

  unsigned version = 0;
  std::string script = register_app(executor, true) +
                       home_folders_data(&version) + EMBEDDED_SCRIPT(core) +
                       EMBEDDED_SCRIPT(home);

  if (run_script(executor, app, "Home folders", script.c_str(),
                 "nexhen://home_folders.js"))
    home_folders_synced(version);
}

void sync_folders(const std::string &args) {
  unsigned instance = 0, seen = 0;

  if (sscanf(args.c_str(), "%u %u", &instance, &seen) != 2)
    return;

  MonoObject *executor = nullptr;
  bool home = false, unknown = false;

  {
    static std::vector<unsigned> reported;
    std::lock_guard<std::mutex> guard(apps_lock);

    for (const ScriptApp &app : script_apps)
      if (app.instance == instance) {
        executor = handle_target(app.executor);
        home = app.home;
      }

    if (!executor && std::find(reported.begin(), reported.end(), instance) ==
                         reported.end()) {
      reported.push_back(instance);
      unknown = true;
    }
  }

  if (unknown)
    hen_log(WARN,
            "[Folders] Instance %u asks for folder updates but its app is "
            "not tracked or was collected",
            instance);

  MonoRoot held(executor);
  unsigned version = 0;
  std::string script =
      executor ? home_folders_update(instance, seen, &version) : std::string();

  if (script.empty())
    return;

  if (run_script(executor, home ? "the home screen" : "the library",
                 "Folder sync", script.c_str(), "nexhen://folders_sync.js") &&
      home)
    home_folders_synced(version);
}

std::string js_string(const std::string &text) {
  std::string out = "\"";

  for (unsigned char c : text) {
    if (c == '"' || c == '\\') {
      out += '\\';
      out += (char)c;
    } else if (c < 0x20) {
      char escaped[8];

      snprintf(escaped, sizeof(escaped), "\\u%04x", c);
      out += escaped;
    } else {
      out += (char)c;
    }
  }

  return out + "\"";
}

void answer_search(const std::string &args) {
  unsigned instance = (unsigned)strtoul(args.c_str(), nullptr, 10);
  std::string text;
  int state = take_search_result(text);

  if (state < 0)
    return;

  MonoObject *executor = nullptr;

  {
    std::lock_guard<std::mutex> guard(apps_lock);

    for (const ScriptApp &app : script_apps)
      if (app.instance == instance && !app.home)
        executor = handle_target(app.executor);
  }

  if (!executor) {
    hen_log(WARN, "[Folders] Search finished but library instance %u is gone",
            instance);
    return;
  }

  MonoRoot held(executor);
  std::string script = std::string(kScriptGlobal) + ".__nexhenSearchDone(" +
                       js_string(text) + ", " + (state ? "true" : "false") +
                       ");\n";

  run_script(executor, "the library", "Search", script.c_str(),
             "nexhen://search.js");
}

void open_search(const std::string &args) {
  size_t space = args.find(' ');
  std::string current =
      space == std::string::npos ? "" : args.substr(space + 1);

  hen_log(INFO, "[Folders] Library search asked for the keyboard");
  request_search_keyboard(current);
}

void *save_quick_menu_slot(void *slot) {
  int wanted = (int)(intptr_t)slot;

  if (ipc_send(SET_SETTING, {QUICK_MENU_SLOT_KEY, (int32_t)wanted}))
    hen_log(INFO, "[QuickMenu] Saved the toolbox entry at slot %d", wanted);
  else
    hen_log(WARN, "[QuickMenu] Could not save the toolbox entry slot %d",
            wanted);

  return nullptr;
}

void note_quick_menu_slot(const std::string &text) {
  int slot = atoi(text.c_str());

  if (slot < 0 || slot > QUICK_MENU_SLOTS ||
      slot == config_integer(QUICK_MENU_SLOT_KEY, 0))
    return;

  pthread_t thread;

  if (!pthread_create(&thread, nullptr, save_quick_menu_slot,
                      (void *)(intptr_t)slot))
    pthread_detach(thread);
}

void console_log_detour(MonoString *message, int level, void *error,
                        void *userarg) {
  if (message && mono_string_length(message) >= (int)sizeof(kLogTag)) {
    std::string text = Mono_to_String(message);

    if (!text.compare(0, sizeof(kLogTag) - 1, kLogTag)) {
      if (text.starts_with(kFoldersClose)) {
        hen_log(INFO, "[Folders] The library asked to close the running app");
        ipc_send(EXIT_APP, {});
        return;
      }

      if (text.starts_with(kFoldersSync)) {
        sync_folders(text.substr(sizeof(kFoldersSync) - 1));
        return;
      }

      if (text.starts_with(kSearchPoll)) {
        answer_search(text.substr(sizeof(kSearchPoll) - 1));
        return;
      }

      if (text.starts_with(kSearchOpen)) {
        open_search(text.substr(sizeof(kSearchOpen) - 1));
        return;
      }

      if (text.starts_with(QUICK_MENU_SLOT_MARK))
        note_quick_menu_slot(text.substr(sizeof(QUICK_MENU_SLOT_MARK) - 1));

      if (text.starts_with(kFoldersSort))
        remember_sort(text.substr(sizeof(kFoldersSort) - 1));

      if (text.starts_with(kFoldersSpaces))
        folder_note_spaces(text.substr(sizeof(kFoldersSpaces) - 1));

      if (text.starts_with(kFoldersReady)) {
        if (!folders_active.exchange(true))
          hen_log(INFO, "[Folders] The home screen patched its tile list, "
                        "folders are active");
      } else if (text.starts_with(kFolderOptions))
        remember_folder_options(text.substr(sizeof(kFolderOptions) - 1));

      hen_log(INFO, "[RNPS] %s", text.c_str());
    }
  }

  ConsoleLog_orig(message, level, error, userarg);
}
}

bool home_folders_active() { return folders_active || apps_adopted; }

bool rn_scripts_adopted() { return apps_adopted; }

bool hook_rn_scripts(MonoImage *image) {
  MonoClass *klass = nullptr;

  adopt_or_release_apps();

  for (const char *name : {"JSJavaScriptExecutor", "JSCJavaScriptExecutor"}) {
    klass =
        image ? mono_class_from_name(image, kExecutorNamespace, name) : nullptr;

    if (klass)
      break;
  }

  if (!klass) {
    hen_log(FAIL, "[Folders] No JavaScript executor class in %s",
            kExecutorNamespace);
    return false;
  }

  uint64_t run = get_address_of_method(image, klass, "RunScript", 1);
  void *run_tramp =
      run ? detour_function(run, (void *)&run_script_detour) : nullptr;

  if (!run_tramp) {
    hen_log(ERROR, "[Folders] RunScript %s",
            run ? "could not be detoured" : "was not found on the executor");
    return false;
  }

  RunScript_orig = reinterpret_cast<decltype(RunScript_orig)>(run_tramp);

  uint64_t log = get_address_of_method(image, klass, "ConsoleLog", 4);
  void *log_tramp =
      log ? detour_function(log, (void *)&console_log_detour) : nullptr;

  if (log_tramp)
    ConsoleLog_orig = reinterpret_cast<decltype(ConsoleLog_orig)>(log_tramp);
  else
    hen_log(WARN,
            "[Folders] ConsoleLog %s, folder messages from the home screen "
            "will not arrive",
            log ? "could not be detoured" : "was not found on the executor");

  hen_log(INFO,
          "[Folders] Script hooks are on %s: RunScript at 0x%lx, ConsoleLog "
          "at 0x%lx",
          mono_class_get_name(klass), (unsigned long)run, (unsigned long)log);

  return true;
}

#endif
