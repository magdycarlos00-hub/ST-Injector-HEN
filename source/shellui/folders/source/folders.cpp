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

#include "json.h"

#include "globals.h"
#include "ipc.h"
#include "log.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"

#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "nav_patch.h"
#include "process.h"
#include "shellui_hooks.h"
#include "utilities.h"

#include <atomic>
#include <chrono>
#include <map>
#include <mutex>

#ifdef __PROSPERO__

using json = nlohmann::json;

namespace {
constexpr char kUriPrefix[] = NAME "?Folder";
constexpr size_t kMaxFolders = 16;
constexpr size_t kMaxTitles = 64;
constexpr size_t kMaxNameBytes = 32;
constexpr auto kOptionsWindow = std::chrono::seconds(3);
constexpr auto kMenuBuildWindow = std::chrono::seconds(1);
constexpr auto kRenameWindow = std::chrono::seconds(60);
constexpr auto kSyncWindow = std::chrono::seconds(5);
constexpr auto kPickWindow = std::chrono::minutes(5);
constexpr int kPageCloseFrames = 30;
constexpr int kNewFolderKeyboardFrames = 45;
constexpr int kKeyboardSettleFrames = 90;
constexpr int kKeyboardWaitFrames = 300;
constexpr int kImeEventsPerFrame = 32;
constexpr int kKeyboardRetries = 2;
constexpr auto kKeyboardTakenWindow = std::chrono::seconds(5);
constexpr int kImeDialogWindow = 2;
constexpr uint32_t kImeCenter = 1;
constexpr uint32_t kImePressClose = 2, kImePressEnter = 3,
                   kImeConfirmPreedit = 5, kImeInsertText = 6,
                   kImeBackspace = 9, kImeDeleteAllBeforeCaret = 10,
                   kImeDeleteAll = 11, kImeAbort = 23, kImeUpdateText = 38,
                   kImeTerminate = 43;
constexpr char kImeNamespace[] = "Sce.PlayStation.Core.Ime";
constexpr char kHomeUri[] = "pshomeui:navigateToHome";

using Folder = FolderSummary;

struct ImePosition {
  float x, y;
  uint32_t horizontal, vertical;
};

std::mutex folders_lock;
std::mutex spaces_lock;
std::map<std::string, char> title_spaces;
std::string options_title;
std::chrono::steady_clock::time_point options_time;
std::string active_menu_title;
std::chrono::steady_clock::time_point menu_until;
int rename_index = -1;
std::chrono::steady_clock::time_point rename_time;
std::string new_folder_title;
std::string pick_title;
std::chrono::steady_clock::time_point pick_time;
bool go_home = false;
bool leave_folder = false;
int close_pages = 0;
int close_wait = 0;
FolderDraftView draft;
unsigned folders_version = 1;
bool sync_pending = false;
std::map<unsigned, std::string> running_sync_state;
std::chrono::steady_clock::time_point sync_deadline;
bool keyboard_request = false;
uint32_t keyboard_client = 0;
uint32_t keyboard_queue = 0;
int keyboard_delay = 0;
int keyboard_waited = 0;
int keyboard_settle = 0;
int keyboard_retries = 0;
std::chrono::steady_clock::time_point keyboard_opened;
std::string keyboard_text;
std::string keyboard_title = "Rename Folder";
bool keyboard_search = false;
std::mutex search_lock;
std::string search_initial;
std::string search_result;
int search_state = -1;

bool valid_title(const std::string &id) {
  if (id.size() != 9 || id == "NPXS40071" || id == "NPXS40139")
    return false;

  for (char c : id)
    if (!isalnum((unsigned char)c))
      return false;

  return true;
}

std::string describe_folders(const std::vector<Folder> &folders) {
  std::string text = std::to_string(folders.size()) + " folder(s)";

  for (const Folder &folder : folders)
    text +=
        " " + folder.name + "[" + std::to_string(folder.titles.size()) + "]";

  return text;
}

std::vector<Folder> load_folders() {
  std::vector<Folder> folders;
  std::string text = read_text_file(HOME_FOLDERS_FILE);
  size_t skipped = 0;

  if (text.empty())
    return folders;

  json root = json::parse(text, nullptr, false);

  if (root.is_discarded() || !root.is_object() || !root.contains("folders") ||
      !root["folders"].is_array()) {
    hen_log(WARN, "[Folders] %s is not a folder list, ignoring it",
            HOME_FOLDERS_FILE);
    return folders;
  }

  for (const json &entry : root["folders"]) {
    if (!entry.is_object() || folders.size() >= kMaxFolders) {
      skipped++;
      continue;
    }

    Folder folder;

    if (entry.contains("name") && entry["name"].is_string())
      folder.name = entry["name"].get<std::string>();

    if (entry.contains("titles") && entry["titles"].is_array())
      for (const json &title : entry["titles"])
        if (title.is_string() && folder.titles.size() < kMaxTitles &&
            valid_title(title.get<std::string>()))
          folder.titles.push_back(title.get<std::string>());

    if (!folder.name.empty() && !folder.titles.empty())
      folders.push_back(folder);
    else
      skipped++;
  }

  if (skipped)
    hen_log(WARN,
            "[Folders] Skipped %lu entry(ies) in %s: no name, no valid title "
            "or past the limit of %lu folders",
            (unsigned long)skipped, HOME_FOLDERS_FILE,
            (unsigned long)kMaxFolders);

  return folders;
}

json folders_json(const std::vector<Folder> &folders, bool icons = false) {
  json list = json::array();
  std::vector<std::string> kept;

  for (const Folder &folder : folders) {
    std::string icon = icons ? folder_icon(folder.titles) : "";

    if (!icon.empty())
      kept.push_back(icon);

    list.push_back(
        {{"name", folder.name}, {"titles", folder.titles}, {"icon", icon}});
  }

  if (icons)
    folder_icons_prune(kept);

  return list;
}

bool save_folders(const std::vector<Folder> &folders) {
  std::string text = json{{"folders", folders_json(folders)}}.dump(2) + "\n";
  std::string temp = std::string(HOME_FOLDERS_FILE) + ".tmp";
  FILE *file = fopen(temp.c_str(), "wb");

  if (!file) {
    hen_log(ERROR, "[Folders] Could not create %s: %s", temp.c_str(),
            strerror(errno));
    return false;
  }

  bool written = fwrite(text.data(), 1, text.size(), file) == text.size();

  written = fclose(file) == 0 && written;

  if (!written || rename(temp.c_str(), HOME_FOLDERS_FILE) != 0) {
    hen_log(ERROR, "[Folders] Could not %s %s: %s",
            written ? "move the new list to" : "write", HOME_FOLDERS_FILE,
            strerror(errno));
    remove(temp.c_str());
    return false;
  }

  hen_log(INFO, "[Folders] Saved %s", describe_folders(folders).c_str());

  return true;
}

int folder_of(const std::vector<Folder> &folders, const std::string &title) {
  for (size_t i = 0; i < folders.size(); i++)
    for (const std::string &member : folders[i].titles)
      if (member == title)
        return (int)i;

  return -1;
}

void remove_title(std::vector<Folder> &folders, const std::string &title) {
  for (Folder &folder : folders)
    std::erase(folder.titles, title);

  std::erase_if(folders,
                [](const Folder &folder) { return folder.titles.empty(); });
}

std::string next_name(const std::vector<Folder> &folders) {
  for (int n = 1;; n++) {
    std::string name = "Folder " + std::to_string(n);
    bool used = false;

    for (const Folder &folder : folders)
      used = used || folder.name == name;

    if (!used)
      return name;
  }
}

void folders_changed() {
  folders_version++;

  if (!home_folders_active()) {
    hen_log(INFO,
            "[Folders] Now at version %u; the home screen is not patched, "
            "reloading it",
            folders_version);
    queue_app_reload(HOMEUI_TITLE_ID);
    return;
  }

  hen_log(INFO, "[Folders] Now at version %u, waiting for the apps to sync",
          folders_version);

  sync_pending = true;
  sync_deadline = std::chrono::steady_clock::now() + kSyncWindow;
}

std::string query_value(const std::string &uri, const std::string &key) {
  for (size_t at = uri.find(key + "="); at != std::string::npos;
       at = uri.find(key + "=", at + 1)) {
    if (at && uri[at - 1] != '&' && uri[at - 1] != '?')
      continue;

    size_t start = at + key.size() + 1;

    return uri.substr(start, uri.find('&', start) - start);
  }

  return {};
}

std::vector<std::string> folder_names() {
  std::lock_guard<std::mutex> guard(folders_lock);
  std::vector<std::string> names;

  for (const Folder &folder : load_folders())
    names.push_back(folder.name);

  return names;
}

std::string clean_folder_name(const std::string &text) {
  std::string name;

  for (unsigned char c : text)
    if (c >= 0x20 && c != 0x7f && c != '\'')
      name += (char)c;

  size_t first = name.find_first_not_of(' ');

  if (first == std::string::npos)
    return {};

  name = name.substr(first, name.find_last_not_of(' ') - first + 1);

  if (name.size() > kMaxNameBytes) {
    name.resize(kMaxNameBytes);

    while (!name.empty() && ((unsigned char)name.back() & 0xC0) == 0x80)
      name.pop_back();

    if (!name.empty() && (unsigned char)name.back() >= 0xC0)
      name.pop_back();
  }

  return name;
}

int folder_rename_index() {
  std::lock_guard<std::mutex> guard(folders_lock);

  if (rename_index < 0)
    return -1;

  if (std::chrono::steady_clock::now() - rename_time > kRenameWindow) {
    rename_index = -1;
    return -1;
  }

  return rename_index;
}

void rename_folder(size_t index, const std::string &text) {
  std::string name = clean_folder_name(text);

  if (name.empty()) {
    hen_log(WARN, "[Folders] Rename ignored, the new name is empty");
    return;
  }

  std::lock_guard<std::mutex> guard(folders_lock);
  std::vector<Folder> folders = load_folders();

  rename_index = -1;

  if (index >= folders.size() || folders[index].name == name) {
    hen_log(INFO, "[Folders] Rename of folder %lu of %lu to %s changes nothing",
            (unsigned long)index, (unsigned long)folders.size(), name.c_str());
    return;
  }

  for (size_t i = 0; i < folders.size(); i++)
    if (i != index && folders[i].name == name) {
      hen_log(WARN, "[Folders] Rename ignored, %s is already a folder",
              name.c_str());
      return;
    }

  hen_log(INFO, "[Folders] Renaming %s to %s", folders[index].name.c_str(),
          name.c_str());
  folders[index].name = name;

  if (!save_folders(folders)) {
    hen_log(ERROR, "[Folders] Could not write %s", HOME_FOLDERS_FILE);
    return;
  }

  folders_changed();
}

std::string pending_folder_title() {
  std::lock_guard<std::mutex> guard(folders_lock);

  return new_folder_title;
}

void create_new_folder(const std::string &text) {
  std::lock_guard<std::mutex> guard(folders_lock);
  std::string title = new_folder_title;

  new_folder_title.clear();

  if (title.empty())
    return;

  std::vector<Folder> folders = load_folders();
  std::string name = clean_folder_name(text);

  remove_title(folders, title);

  for (const Folder &folder : folders)
    if (folder.name == name) {
      hen_log(WARN, "[Folders] %s is already a folder, using a free name",
              name.c_str());
      name.clear();
    }

  if (name.empty())
    name = next_name(folders);

  if (folders.size() >= kMaxFolders) {
    hen_log(WARN, "[Folders] No room for a new folder for %s", title.c_str());
    return;
  }

  folders.push_back({name, {title}});

  if (!save_folders(folders)) {
    hen_log(ERROR, "[Folders] Could not write %s", HOME_FOLDERS_FILE);
    return;
  }

  hen_log(INFO, "[Folders] %s added to new folder %s", title.c_str(),
          name.c_str());
  folders_changed();
}

MonoClass *ime_class(const char *name) {
  static MonoImage *image = nullptr;

  if (!image)
    image = get_dll_image("Sce.PlayStation.Ime.dll");

  return image ? mono_class_from_name(image, kImeNamespace, name) : nullptr;
}

MonoClassField *object_field(MonoObject *object, const char *name) {
  MonoClassField *field =
      object
          ? mono_class_get_field_from_name(mono_object_get_class(object), name)
          : nullptr;

  if (!field)
    hen_log(FAIL, "[Folders] The keyboard has no field %s", name);

  return field;
}

void set_field(MonoObject *object, const char *name, void *value) {
  if (MonoClassField *field = object_field(object, name))
    mono_field_set_value(object, field, value);
}

uint32_t read_uint(MonoObject *object, const char *name) {
  uint32_t value = 0;

  if (MonoClassField *field = object_field(object, name))
    mono_field_get_value(object, field, &value);

  return value;
}

MonoObject *new_event_queue() {
  MonoClass *edit = pui_class(pui_ui3, "TextFieldEditIme");
  MonoClassField *history =
      edit ? mono_class_get_field_from_name(edit, "imeEventHistory") : nullptr;
  MonoClass *klass =
      history ? mono_class_from_mono_type(mono_field_get_type(history))
              : nullptr;
  MonoRoot queue(new_object(klass));
  int ok = 0;

  if (!queue.get())
    return nullptr;

  invoke_managed(find_method(klass, ".ctor", 0), queue.get(), nullptr, &ok);

  if (!ok) {
    int capacity = kImeEventsPerFrame;
    void *args[] = {&capacity};

    invoke_by_desc(klass, ":.ctor(int)", queue.get(), args, &ok);
  }

  return ok ? queue.get() : nullptr;
}

void close_keyboard() {
  if (MonoObject *client = handle_target(keyboard_client))
    invoke_managed(find_method(mono_object_get_class(client), "Close", 0),
                   client);

  release_handle(&keyboard_client);
  release_handle(&keyboard_queue);
  keyboard_text.clear();
}

bool open_keyboard(const std::string &name) {
  MonoClass *client_class = ime_class("ImeClient");
  MonoClass *param_class = ime_class("ImeParam");
  MonoClass *handler_class = ime_class("ImeEventHandler");
  MonoClass *delegate_class =
      mono_class_from_name(mono_get_corlib(), "System", "Delegate");

  if (!client_class || !param_class || !handler_class || !delegate_class) {
    hen_log(FAIL, "[Folders] The keyboard classes are missing");
    return false;
  }

  MonoRoot client(new_instance(client_class));
  MonoRoot queue(new_event_queue());
  MonoRoot blank(new_instance(param_class));

  if (!client.get() || !queue.get() || !blank.get()) {
    hen_log(ERROR, "[Folders] Could not make the keyboard client (%d %d %d)",
            client.get() != nullptr, queue.get() != nullptr,
            blank.get() != nullptr);
    return false;
  }

  MonoObject *initial = blank.get();
  void *init_args[] = {&initial};
  int ok = 0;

  invoke_managed(find_method(client_class, "InitImeParam", 1), client.get(),
                 init_args, &ok);

  MonoRoot param(ok && initial ? initial : blank.get());
  MonoString *method = mono_string_new(Root_Domain, "Enqueue");
  void *bind_args[] = {
      mono_type_get_object(Root_Domain, mono_class_get_type(handler_class)),
      queue.get(), method};
  MonoRoot handler(invoke_by_desc(delegate_class,
                                  ":CreateDelegate(System.Type,object,string)",
                                  nullptr, bind_args, &ok));

  if (!handler.get()) {
    hen_log(ERROR, "[Folders] Could not bind the keyboard events");
    return false;
  }

  MonoObject *settings = param.get();
  int user = -1;
  int window = kImeDialogWindow;
  uint16_t length = kMaxNameBytes;
  ImePosition position = {960.0f, 540.0f, kImeCenter, kImeCenter};

  if (!sceUserServiceGetForegroundUser(&user))
    set_field(settings, "UserId", &user);

  set_field(settings, "ImeType", &window);
  set_field(settings, "MaxStringLength", &length);
  set_field(settings, "DialogPositionInfo", &position);
  set_field(settings, "Title",
            mono_string_new(Root_Domain, keyboard_title.c_str()));
  set_field(settings, "InitString", mono_string_new(Root_Domain, name.c_str()));
  set_field(settings, "Handler", handler.get());

  void *open_args[] = {settings};
  MonoObject *result = invoke_managed(find_method(client_class, "Open", 1),
                                      client.get(), open_args, &ok);
  int code = ok ? MonoResult<int>(result) : -1;

  if (!ok || code < 0) {
    hen_log(ERROR, "[Folders] The keyboard did not open (%s, 0x%x)",
            ok ? "refused" : "call failed", (unsigned)code);
    invoke_managed(find_method(client_class, "Close", 0), client.get());
    return false;
  }

  hen_log(INFO, "[Folders] Keyboard open for %s", name.c_str());
  keyboard_client = mono_gchandle_new(client.get(), 0);
  keyboard_queue = mono_gchandle_new(queue.get(), 0);
  keyboard_text = name;
  keyboard_opened = std::chrono::steady_clock::now();

  return true;
}

bool next_keyboard_event(MonoObject *queue, uint32_t &id, std::string &text,
                         bool &has_text) {
  MonoClass *klass = mono_object_get_class(queue);
  int ok = 0;
  int count = MonoResult<int>(invoke_managed(
      property_accessor(klass, "Count", false), queue, nullptr, &ok));

  if (!ok || count <= 0)
    return false;

  MonoRoot event(
      invoke_managed(find_method(klass, "Dequeue", 0), queue, nullptr, &ok));

  if (!ok || !event.get())
    return false;

  id = read_uint(event.get(), "Id");

  MonoRoot param(get_field_value(event.get(), "Param"));
  MonoString *confirmed =
      param.get() ? reinterpret_cast<MonoString *>(
                        get_field_value(param.get(), "ConfirmedString"))
                  : nullptr;

  has_text = confirmed != nullptr;
  text = Mono_to_String(confirmed);

  return true;
}

void pop_character(std::string &text) {
  while (!text.empty()) {
    unsigned char last = text.back();

    text.pop_back();

    if ((last & 0xC0) != 0x80)
      break;
  }
}

void run_folder_sync_fallback() {
  bool reload = false;

  {
    std::lock_guard<std::mutex> guard(folders_lock);

    if (sync_pending && std::chrono::steady_clock::now() > sync_deadline) {
      sync_pending = false;
      reload = true;
    }
  }

  if (!reload)
    return;

  hen_log(WARN,
          "[Folders] The home screen did not pick up the change, reloading "
          "it");
  queue_app_reload(HOMEUI_TITLE_ID);
}

void run_page_closing() {
  if (close_pages <= 0)
    return;

  if (close_wait > 0) {
    close_wait--;
    return;
  }

  close_pages--;
  close_wait = kPageCloseFrames;

  if (!close_settings_page()) {
    close_pages = 0;
    go_home = true;
  }
}

void finish_search(const std::string &text, bool accepted) {
  std::lock_guard<std::mutex> guard(search_lock);

  search_result = text;
  search_state = accepted ? 1 : 0;
}

void run_keyboard_request() {
  if (!keyboard_request)
    return;

  if (keyboard_search) {
    std::string initial;

    {
      std::lock_guard<std::mutex> guard(search_lock);
      initial = search_initial;
    }

    keyboard_request = false;
    close_keyboard();

    if (!open_keyboard(initial)) {
      close_keyboard();
      keyboard_search = false;
      finish_search(initial, false);
    }

    return;
  }

  if (keyboard_delay > 0) {
    keyboard_delay--;
    return;
  }

  if (settings_page_open() && keyboard_waited < kKeyboardWaitFrames) {
    keyboard_waited++;
    keyboard_settle = 0;
    return;
  }

  if (keyboard_settle < kKeyboardSettleFrames) {
    keyboard_settle++;
    return;
  }

  keyboard_waited = 0;
  keyboard_settle = 0;
  keyboard_request = false;
  close_keyboard();

  int index = folder_rename_index();
  std::vector<std::string> names = folder_names();
  std::string creating = pending_folder_title();
  std::string initial;

  if (!creating.empty()) {
    std::lock_guard<std::mutex> guard(folders_lock);
    initial = next_name(load_folders());
  } else if (index >= 0 && (size_t)index < names.size()) {
    initial = names[index];
  } else {
    return;
  }

  if (open_keyboard(initial))
    return;

  close_keyboard();

  if (keyboard_retries >= kKeyboardRetries) {
    if (!creating.empty())
      create_new_folder("");

    return;
  }

  keyboard_retries++;
  keyboard_request = true;
  keyboard_delay = kNewFolderKeyboardFrames;

  {
    std::lock_guard<std::mutex> guard(folders_lock);
    rename_time = std::chrono::steady_clock::now();
  }

  hen_log(WARN, "[Folders] The keyboard did not open, trying again (%d of %d)",
          keyboard_retries, kKeyboardRetries);
}

void run_keyboard_events() {
  if (!keyboard_client)
    return;

  MonoObject *client = handle_target(keyboard_client);
  MonoObject *queue = handle_target(keyboard_queue);
  bool done = false, accepted = false;
  uint32_t closed_by = 0;
  std::string result;

  if (client)
    invoke_managed(find_method(mono_object_get_class(client), "Update", 0),
                   client);

  for (int i = 0; queue && !done && i < kImeEventsPerFrame; i++) {
    uint32_t id = 0;
    std::string text;
    bool has_text = false;

    if (!next_keyboard_event(queue, id, text, has_text))
      break;

    switch (id) {
    case kImeConfirmPreedit:
    case kImeInsertText:
      keyboard_text += text;
      break;

    case kImeUpdateText:
      if (has_text)
        keyboard_text = text;

      break;

    case kImeBackspace:
      pop_character(keyboard_text);
      break;

    case kImeDeleteAllBeforeCaret:
    case kImeDeleteAll:
      keyboard_text.clear();
      break;

    case kImePressEnter:
      result = text.empty() ? keyboard_text : text;
      accepted = done = true;
      break;

    case kImePressClose:
    case kImeAbort:
    case kImeTerminate:
      closed_by = id;
      done = true;
      break;
    }
  }

  if (!done)
    return;

  if (keyboard_search) {
    close_keyboard();
    keyboard_search = false;
    finish_search(result, accepted);
    hen_log(INFO, "[Folders] Search keyboard %s",
            accepted ? "returned a search" : "closed without a search");
    return;
  }

  int index = folder_rename_index();
  bool creating = !pending_folder_title().empty();

  close_keyboard();

  if (!accepted) {
    bool taken = closed_by != kImePressClose && (index >= 0 || creating) &&
                 keyboard_retries < kKeyboardRetries &&
                 std::chrono::steady_clock::now() - keyboard_opened <=
                     kKeyboardTakenWindow;

    if (taken) {
      keyboard_retries++;
      keyboard_request = true;
      keyboard_delay = kNewFolderKeyboardFrames;

      {
        std::lock_guard<std::mutex> guard(folders_lock);
        rename_time = std::chrono::steady_clock::now();
      }

      hen_log(WARN,
              "[Folders] Keyboard was closed by event %u, opening it again",
              closed_by);
      return;
    }

    hen_log(WARN, "[Folders] Keyboard closed without a new name (event %u)",
            closed_by);

    if (creating)
      create_new_folder("");

    return;
  }

  hen_log(INFO, "[Folders] Keyboard returned %s for folder %d", result.c_str(),
          index);

  if (creating)
    create_new_folder(result);
  else if (index >= 0)
    rename_folder(index, result);
}

void *leave_folder_thread(void *) {
  launch_by_uri("pshomeui:navigateToHome?bootCondition=psButton");

  return nullptr;
}

void run_go_home() {
  if (leave_folder) {
    leave_folder = false;
    hen_log(INFO, "[Folders] The open folder emptied, going home");

    pthread_t thread;

    if (!pthread_create(&thread, nullptr, leave_folder_thread, nullptr))
      pthread_detach(thread);
  }

  if (!go_home || !boot_available())
    return;

  go_home = false;

  MonoRoot home(
      reinterpret_cast<MonoObject *>(mono_string_new(Root_Domain, kHomeUri)));
  MonoRoot none(
      reinterpret_cast<MonoObject *>(mono_string_new(Root_Domain, "")));

  if (home.get() && none.get())
    boot_uri(reinterpret_cast<MonoString *>(home.get()), 0,
             reinterpret_cast<MonoString *>(none.get()));
}
}

std::vector<FolderOption> folder_options(const std::string &title) {
  std::vector<FolderOption> options;

  if (!valid_title(title))
    return options;

  std::lock_guard<std::mutex> guard(folders_lock);
  std::vector<Folder> folders = load_folders();
  int current = folder_of(folders, title);
  std::string prefix = kUriPrefix;
  std::string suffix = "&titleid=" + title;

  if (current >= 0) {
    hen_log(INFO, "[Folders] Options for %s: it is in %s, offering Remove",
            title.c_str(), folders[current].name.c_str());
    options.push_back({"MENU_ID_FOLDER_REMOVE",
                       "★ Remove from " + folders[current].name,
                       prefix + "Remove" + suffix});
    return options;
  }

  hen_log(INFO, "[Folders] Options for %s: in no folder, offering Add (%s)",
          title.c_str(), describe_folders(folders).c_str());
  options.push_back(
      {"MENU_ID_FOLDER_PICK", "★ Add to Folder", prefix + "Pick" + suffix});

  return options;
}

FolderUri handle_folder_uri(const std::string &uri) {
  size_t at = uri.find(kUriPrefix);

  if (at == std::string::npos)
    return FolderUri::NotOurs;

  std::string action = uri.substr(at + sizeof(kUriPrefix) - 1);
  std::string title = query_value(uri, "titleid");

  if (!valid_title(title)) {
    hen_log(WARN, "[Folders] Ignoring %s: no title id", uri.c_str());
    return FolderUri::Done;
  }

  std::lock_guard<std::mutex> guard(folders_lock);
  std::vector<Folder> folders = load_folders();
  std::string result;
  bool emptied = false;

  hen_log(INFO, "[Folders] Action %s with %s", uri.c_str() + at,
          describe_folders(folders).c_str());

  if (action.starts_with("Pick")) {
    pick_title = title;
    pick_time = std::chrono::steady_clock::now();

    return FolderUri::OpenPick;
  }

  if (action.starts_with("Edit")) {
    int index = folder_of(folders, title);

    if (index < 0) {
      hen_log(WARN, "[Folders] No folder holds %s to edit", title.c_str());
      return FolderUri::Done;
    }

    draft = FolderDraftView{};
    draft.active = true;
    draft.edit = true;
    draft.slot = index;
    draft.folder = folders[index].name;
    draft.titles = folders[index].titles;

    return FolderUri::OpenEdit;
  }

  if (action.starts_with("Rename")) {
    int index = folder_of(folders, title);

    if (index < 0) {
      hen_log(WARN, "[Folders] No folder holds %s to rename", title.c_str());
      return FolderUri::Done;
    }

    rename_index = index;
    rename_time = std::chrono::steady_clock::now();
    new_folder_title.clear();
    keyboard_request = true;
    keyboard_retries = 0;
    keyboard_delay = 0;
    keyboard_title = "Rename Folder";
    keyboard_search = false;

    return FolderUri::OpenRename;
  }

  if (action.starts_with("Delete")) {
    int index = folder_of(folders, title);

    if (index >= 0) {
      result = "is no longer in " + folders[index].name + ", folder deleted";
      folders.erase(folders.begin() + index);
    }
  } else if (action.starts_with("New")) {
    remove_title(folders, title);

    if (folders.size() < kMaxFolders) {
      folders.push_back({next_name(folders), {title}});
      result = "added to new " + folders.back().name;
    }
  } else if (action.starts_with("Remove")) {
    int index = folder_of(folders, title);

    emptied = index >= 0 && folders[index].titles.size() <= 1;
    remove_title(folders, title);
    result = "removed from its folder";
  }

  if (result.empty()) {
    hen_log(WARN, "[Folders] Nothing to do for %s", uri.c_str());
    return FolderUri::Done;
  }

  if (!save_folders(folders)) {
    hen_log(ERROR, "[Folders] Could not write %s", HOME_FOLDERS_FILE);
    return FolderUri::Done;
  }

  hen_log(INFO, "[Folders] %s %s", title.c_str(), result.c_str());
  folders_changed();

  if (emptied) {
    leave_folder = true;
  }

  return FolderUri::Done;
}

static std::string home_running_data(std::string *title_out = nullptr,
                                     bool *media_out = nullptr) {
  std::string running = is_app_running() ? app_tid() : "";
  static std::string cached_title;
  static bool cached_media = false;

  if (running != cached_title) {
    cached_title = running;
    cached_media = false;

    if (!running.empty()) {
      for (const char *base :
           {"/system_data/priv/appmeta/", "/user/appmeta/",
            "/system_data/priv/appmeta/external/", "/user/appmeta/external/"}) {
        std::string metadata =
            read_text_file(std::string(base) + running + "/param.json");

        if (metadata.empty())
          continue;

        json app = json::parse(metadata, nullptr, false);

        if (!app.is_discarded() && app.contains("applicationCategoryType") &&
            app["applicationCategoryType"].is_number())
          cached_media = app["applicationCategoryType"].get<int>() > 0;

        break;
      }
    }
  }

  if (title_out)
    *title_out = running;
  if (media_out)
    *media_out = cached_media;

  return std::string(kScriptGlobal) +
         ".__nexhenRunningTitle = " + json(running).dump() + ";\n" +
         std::string(kScriptGlobal) +
         ".__nexhenRunningMedia = " + (cached_media ? "true" : "false") +
         ";\n" + std::string(kScriptGlobal) +
         ".__nexhenTitleIds = " + (show_title_ids.load() ? "true" : "false") +
         ";\n";
}

static std::mutex versions_lock;
static std::string versions_text = "{}";
static std::atomic<unsigned> versions_generation{0};
static std::atomic<bool> versions_busy{false};

static void *title_versions_thread(void *) {
  std::string blob;

  if (ipc_send(LIST, {(int32_t)LIST_VERSIONS}, &blob)) {
    json versions = json::parse(blob, nullptr, false);

    if (versions.is_object()) {
      std::string text = versions.dump(-1, ' ', true);
      std::lock_guard<std::mutex> guard(versions_lock);

      if (text != versions_text) {
        versions_text = text;
        versions_generation++;
        hen_log(INFO, "[Folders] Got the app version of %lu title(s)",
                (unsigned long)versions.size());
      }
    }
  } else {
    hen_log(WARN, "[Folders] The daemon gave no app versions");
  }

  versions_busy = false;

  return nullptr;
}

static void refresh_title_versions() {
  if (!show_title_ids.load() || versions_busy.exchange(true))
    return;

  pthread_t thread;

  if (pthread_create(&thread, nullptr, title_versions_thread, nullptr))
    versions_busy = false;
  else
    pthread_detach(thread);
}

static std::string title_versions_data() {
  std::lock_guard<std::mutex> guard(versions_lock);

  return std::string(kScriptGlobal) + ".__nexhenVersions = " + versions_text +
         ";\n";
}

std::string home_folders_data(unsigned *version) {
  std::lock_guard<std::mutex> guard(folders_lock);
  std::vector<Folder> folders = load_folders();

  if (version)
    *version = folders_version;

  hen_log(INFO, "[Folders] Giving a new app version %u: %s", folders_version,
          describe_folders(folders).c_str());
  refresh_title_versions();

  return std::string(kScriptGlobal) + ".__nexhenFolders = " +
         folders_json(folders, true).dump(-1, ' ', true) + ";\n" +
         std::string(kScriptGlobal) +
         ".__nexhenFoldersVersion = " + std::to_string(folders_version) +
         ";\n" + home_running_data() + title_versions_data();
}

std::string home_folders_update(unsigned instance, unsigned seen,
                                unsigned *version) {
  std::lock_guard<std::mutex> guard(folders_lock);
  *version = folders_version;
  std::string running;
  bool media = false;
  std::string running_script = home_running_data(&running, &media);
  std::string state = running + (media ? "|media" : "|game") +
                      (show_title_ids.load() ? "|ids" : "") + "|" +
                      std::to_string(versions_generation.load());
  auto previous = running_sync_state.find(instance);
  bool running_changed =
      previous == running_sync_state.end() || previous->second != state;

  if (!running_changed && seen == folders_version)
    return {};

  if (running_changed) {
    running_sync_state[instance] = state;
    refresh_title_versions();
  }

  hen_log(INFO,
          "[Folders] Updating instance %u: it has version %u, the list is at "
          "%u, running app %s%s",
          instance, seen, folders_version, state.c_str(),
          running_changed ? " (changed)" : "");

  std::string script =
      running_changed ? running_script + title_versions_data() : std::string();

  if (seen != folders_version)
    script += std::string(kScriptGlobal) + ".__nexhenFoldersSync(" +
              folders_json(load_folders(), true).dump(-1, ' ', true) + ", " +
              std::to_string(folders_version) + ");\n";

  return script;
}

void home_folders_synced(unsigned version) {
  std::lock_guard<std::mutex> guard(folders_lock);

  if (version == folders_version) {
    if (sync_pending)
      hen_log(INFO, "[Folders] The home screen took version %u", version);

    sync_pending = false;
  }
}

void remember_folder_options(const std::string &title) {
  if (!valid_title(title)) {
    hen_log(WARN, "[Folders] Options pressed on %s, not a title id",
            title.c_str());
    return;
  }

  hen_log(INFO, "[Folders] Options pressed on %s", title.c_str());

  std::lock_guard<std::mutex> guard(folders_lock);

  active_menu_title.clear();
  options_title = title;
  options_time = std::chrono::steady_clock::now();
}

FolderMenuStep folder_menu_step(const std::string &title,
                                std::string *folder_title) {
  std::lock_guard<std::mutex> guard(folders_lock);
  auto now = std::chrono::steady_clock::now();

  if (!active_menu_title.empty() && now < menu_until &&
      (title.empty() || title == active_menu_title))
    return FolderMenuStep::Drop;

  active_menu_title.clear();

  if (options_title.empty())
    return FolderMenuStep::None;

  if (now - options_time > kOptionsWindow) {
    hen_log(INFO, "[Folders] The Options press on %s expired before a menu",
            options_title.c_str());
    options_title.clear();
    return FolderMenuStep::None;
  }

  if (!title.empty() && title != options_title)
    return FolderMenuStep::None;

  hen_log(INFO, "[Folders] Building the folder menu for %s",
          options_title.c_str());

  if (folder_title)
    *folder_title = options_title;

  active_menu_title.swap(options_title);
  menu_until = now + kMenuBuildWindow;

  return FolderMenuStep::Start;
}

std::vector<FolderSummary> folder_list() {
  std::lock_guard<std::mutex> guard(folders_lock);

  return load_folders();
}

void pick_new_folder() {
  std::string title;

  {
    std::lock_guard<std::mutex> guard(folders_lock);

    if (!pick_title.empty() &&
        std::chrono::steady_clock::now() - pick_time <= kPickWindow)
      title = pick_title;

    pick_title.clear();
  }

  if (title.empty()) {
    hen_log(WARN, "[Folders] No game is waiting for a folder");
    return;
  }

  std::lock_guard<std::mutex> guard(folders_lock);

  hen_log(INFO, "[Folders] New folder for %s waits for its name",
          title.c_str());

  new_folder_title = title;
  rename_index = -1;
  rename_time = std::chrono::steady_clock::now();
  keyboard_request = true;
  keyboard_retries = 0;
  keyboard_delay = kNewFolderKeyboardFrames;
  keyboard_title = "Folder Name";
  keyboard_search = false;

  close_pages = 1;
  close_wait = 0;
}

void request_search_keyboard(const std::string &current) {
  {
    std::lock_guard<std::mutex> guard(search_lock);

    search_initial = current;
    search_result.clear();
    search_state = -1;
  }

  keyboard_title = "Search";
  keyboard_search = true;
  keyboard_retries = 0;
  keyboard_delay = 0;
  keyboard_request = true;
}

int take_search_result(std::string &text) {
  std::lock_guard<std::mutex> guard(search_lock);
  int state = search_state;

  if (state >= 0) {
    text = search_result;
    search_state = -1;
  }

  return state;
}

void close_folder_pages(int pages) {
  close_pages = pages;
  close_wait = 0;
}

void folder_draft_begin(int slot) {
  std::lock_guard<std::mutex> guard(folders_lock);
  std::vector<Folder> folders = load_folders();
  std::string title = pick_title;

  if (title.empty() ||
      std::chrono::steady_clock::now() - pick_time > kPickWindow || slot < 0 ||
      (size_t)slot >= folders.size()) {
    draft.active = false;
    hen_log(WARN, "[Folders] No game is waiting to be sorted into folder %d",
            slot);
    return;
  }

  const Folder &folder = folders[slot];

  if (draft.active && draft.slot == slot && draft.folder == folder.name &&
      draft.added == title && draft.titles.size() == folder.titles.size() + 1)
    return;

  hen_log(INFO, "[Folders] Sorting %s into %s (%lu title(s) there)",
          title.c_str(), folder.name.c_str(),
          (unsigned long)folder.titles.size());

  draft = FolderDraftView{};
  draft.active = true;
  draft.slot = slot;
  draft.folder = folder.name;
  draft.added = title;
  draft.titles.push_back(title);

  for (const std::string &member : folder.titles)
    if (member != title)
      draft.titles.push_back(member);
}

FolderDraftView folder_draft() {
  std::lock_guard<std::mutex> guard(folders_lock);

  return draft;
}

int folder_draft_swap(int slot, int delta) {
  std::lock_guard<std::mutex> guard(folders_lock);
  int count = (int)draft.titles.size();
  int target = slot + delta;

  if (!draft.active || slot < 0 || slot >= count || target < 0 ||
      target >= count)
    return -1;

  std::swap(draft.titles[slot], draft.titles[target]);

  return target;
}

bool folder_draft_commit() {
  std::lock_guard<std::mutex> guard(folders_lock);

  if (!draft.active) {
    hen_log(WARN, "[Folders] Nothing is being sorted, nothing to save");
    return false;
  }

  hen_log(INFO, "[Folders] Saving %s with %lu title(s)", draft.folder.c_str(),
          (unsigned long)draft.titles.size());

  std::vector<Folder> folders = load_folders();
  int index = -1;

  for (size_t i = 0; i < folders.size(); i++)
    if (index < 0 && folders[i].name == draft.folder)
      index = (int)i;

  draft.active = false;

  if (index < 0) {
    hen_log(ERROR, "[Folders] The folder being sorted is gone");
    return false;
  }

  std::vector<std::string> titles;

  for (const std::string &title : draft.titles)
    if (valid_title(title) && titles.size() < kMaxTitles &&
        std::find(titles.begin(), titles.end(), title) == titles.end())
      titles.push_back(title);

  for (size_t i = 0; i < folders.size(); i++)
    if ((int)i != index)
      for (const std::string &title : titles)
        std::erase(folders[i].titles, title);

  folders[index].titles = titles;

  std::erase_if(folders,
                [](const Folder &folder) { return folder.titles.empty(); });

  pick_title.clear();

  if (!save_folders(folders)) {
    hen_log(ERROR, "[Folders] Could not write %s", HOME_FOLDERS_FILE);
    return false;
  }

  folders_changed();

  return true;
}

void run_pending_folder_edit() {
  run_folder_sync_fallback();
  run_page_closing();
  run_keyboard_request();
  run_keyboard_events();
  run_go_home();
}

void folder_note_spaces(const std::string &text) {
  size_t gap = text.find(' ');

  if (gap == std::string::npos)
    return;

  std::string space = text.substr(0, gap);
  char mark = space == "media" ? 'm' : space == "game" ? 'g' : 0;

  if (!mark)
    return;

  std::lock_guard<std::mutex> guard(spaces_lock);
  size_t at = gap + 1;

  while (at < text.size()) {
    size_t end = text.find(',', at);

    if (end == std::string::npos)
      end = text.size();

    std::string title = text.substr(at, end - at);

    if (valid_title(title))
      title_spaces[title] = mark;

    at = end + 1;
  }
}

bool folder_matches_pick(const FolderSummary &folder) {
  std::string title;

  {
    std::lock_guard<std::mutex> guard(folders_lock);

    title = pick_title;
  }

  std::lock_guard<std::mutex> guard(spaces_lock);
  auto mine = title_spaces.find(title);

  if (mine == title_spaces.end())
    return true;

  for (const std::string &member : folder.titles) {
    auto theirs = title_spaces.find(member);

    if (theirs != title_spaces.end())
      return theirs->second == mine->second;
  }

  return true;
}

#endif
