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

// Mono/PUI features ported from OSM-Made/Orbis-Toolbox.

#include "config.h"
#include "ipc.h"
#include "log.h"
#include "payload.h"
#include "process.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "helpers.h"
#include "hooks_internal.h"
#include "nav_patch.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "ui.h"
#include "utilities.h"

#include <cmath>
#include <sys/syscall.h>

#ifdef __ORBIS__

unsigned option_quit_hook, option_build_hook, option_add_hook;
static MonoObject *option_cheats_owner;
void (*option_add)(MonoObject *, MonoString *, uint64_t, uint64_t, MonoString *,
                   MonoString *);

static bool game_title(const std::string &id) {
  static constexpr const char *games[] = {"CUSA", "SCES", "SCUS", "SLES",
                                          "SLPM", "SLPS", "SLUS"};

  for (const char *prefix : games)
    if (id.compare(0, 4, prefix) == 0)
      return true;

  return false;
}

static void add_cheats_option(MonoObject *factory, MonoString *title) {
  MonoRoot label(
      (MonoObject *)mono_string_new(Root_Domain, "★ " NAME_SYM " Cheats"));
  MonoRoot uri((MonoObject *)mono_string_new(
      Root_Domain, "pssettings:play?mode=settings&function=nexhen_toolbox&"
                   "section=cheats"));

  if (!label.get() || !uri.get())
    return;

  option_add(factory, (MonoString *)label.get(), 0, 0, title,
             (MonoString *)uri.get());
  option_cheats_owner = factory;
}

static void add_delete_update_option(MonoObject *factory, MonoString *title,
                                     const std::string &id) {
  if (id.size() != 9)
    return;

  for (char c : id)
    if (!isalnum((unsigned char)c))
      return;

  MonoRoot label((MonoObject *)mono_string_new(Root_Domain, "★ Delete Update"));
  MonoRoot uri((MonoObject *)mono_string_new(
      Root_Domain, ("appinst:pat-uninstall?titleid=" + id).c_str()));

  if (!label.get() || !uri.get())
    return;

  option_add(factory, (MonoString *)label.get(), 0, 0, title,
             (MonoString *)uri.get());
}

uint64_t option_quit_detour(MonoObject *factory, MonoString *title) {
  MonoHookScope active;

  if (!stopping() && factory && title && option_add &&
      factory != option_cheats_owner && game_title(Mono_to_String(title)))
    add_cheats_option(factory, title);

  return original<uint64_t (*)(MonoObject *, MonoString *)>(option_quit_hook)(
      factory, title);
}

uint64_t option_build_detour(MonoObject *factory) {
  MonoHookScope active;
  const bool ours =
      !stopping() && factory && option_add && factory != option_cheats_owner;
  const std::string id =
      ours ? get_property_value(factory, "TitleId") : std::string();
  MonoRoot title(game_title(id)
                     ? (MonoObject *)mono_string_new(Root_Domain, id.c_str())
                     : nullptr);

  if (title.get())
    add_cheats_option(factory, (MonoString *)title.get());

  uint64_t result =
      original<uint64_t (*)(MonoObject *)>(option_build_hook)(factory);

  if (title.get() && !stopping())
    add_delete_update_option(factory, (MonoString *)title.get(), id);

  option_cheats_owner = nullptr;

  return result;
}

static bool foreign_option_label(const std::string &label) {
  std::string lower = label;

  for (char &c : lower)
    c = (char)tolower((unsigned char)c);

  return lower.find("goldhen") != std::string::npos;
}

void option_add_detour(MonoObject *factory, MonoString *label, uint64_t first,
                       uint64_t second, MonoString *title, MonoString *uri) {
  MonoHookScope active;

  const std::string text = label ? Mono_to_String(label) : std::string();
  const bool foreign = !stopping() && foreign_option_label(text);

  if (foreign)
    return;

  original<void (*)(MonoObject *, MonoString *, uint64_t, uint64_t,
                    MonoString *, MonoString *)>(option_add_hook)(
      factory, label, first, second, title, uri);
}

#endif

#ifdef __PROSPERO__

static std::string option_title_id(const std::string &url) {
  const size_t fragment = url.find('#');
  const size_t end = std::min(fragment, url.size());
  for (const char *key : {"titleid=", "id="}) {
    size_t at = url.find('?');
    while (at < end) {
      const size_t start = at + 1;
      at = std::min(url.find('&', start), end);
      const size_t n = strlen(key);
      if (at - start != n + 9 ||
          strncasecmp(url.data() + start, key, n) != 0)
        continue;
      std::string title = url.substr(start + n, 9);
      if (std::all_of(title.begin(), title.end(),
                      [](unsigned char c) { return isalnum(c); }))
        return title;
    }
  }

  return {};
}

static bool option_contains_title(const std::string &url,
                                  const std::string &title) {
  if (title.empty())
    return false;

  const std::string key = "nexhenTitles=";
  size_t start = url.find(key);

  if (start == std::string::npos)
    return false;

  start += key.size();
  size_t end = url.find_first_of("&#", start);
  std::string titles = url.substr(start, end - start);

  for (size_t at = 0; at < titles.size(); ++at)
    if (titles[at] == '%' && at + 2 < titles.size() &&
        tolower((unsigned char)titles[at + 1]) == '2' &&
        tolower((unsigned char)titles[at + 2]) == 'c') {
      titles.replace(at, 3, ",");
    }

  size_t at = 0;
  while (at <= titles.size()) {
    size_t separator = titles.find(',', at);
    if (separator == std::string::npos)
      separator = titles.size();

    if (titles.compare(at, separator - at, title) == 0)
      return true;

    if (separator == titles.size())
      break;
    at = separator + 1;
  }

  return false;
}

static void add_option_entry(MonoObject *inst, MonoObject *array,
                             const char *id, const std::string &label,
                             const std::string &url, MonoString *actionId,
                             MonoObject *subMenu, bool enable) {
  MonoRoot id_root(
      reinterpret_cast<MonoObject *>(mono_string_new(Root_Domain, id)));
  MonoRoot label_root(reinterpret_cast<MonoObject *>(
      mono_string_new(Root_Domain, label.c_str())));
  MonoRoot url_root(reinterpret_cast<MonoObject *>(
      mono_string_new(Root_Domain, url.c_str())));

  createJson_orig(inst, array, reinterpret_cast<MonoString *>(id_root.get()),
                  reinterpret_cast<MonoString *>(label_root.get()),
                  reinterpret_cast<MonoString *>(url_root.get()), actionId,
                  nullptr, subMenu, enable);
}

void create_json_detour(MonoObject *inst, MonoObject *array, MonoString *id,
                        MonoString *label, MonoString *actionUrl,
                        MonoString *actionId, MonoString *messageId,
                        MonoObject *subMenu, bool enable) {
  std::string id_string = Mono_to_String(id);
  std::string url = Mono_to_String(actionUrl);
  std::string title = option_title_id(url);
  std::string label_text = Mono_to_String(label);
  bool play_label = label_text == "Play" || label_text == "Play Game" ||
                    label_text == "Start";
  bool play_uri = url.find("psgm:play") != std::string::npos;
  std::string running_title = (play_label || play_uri) ? app_tid() : "";

  bool close_running_game =
      (play_label || play_uri) && !title.empty() && title == running_title;
  bool close_running_folder =
      play_label && option_contains_title(url, running_title);
  close_running_game = close_running_game || close_running_folder;

  MonoRoot close_label(close_running_game
                           ? reinterpret_cast<MonoObject *>(
                                 mono_string_new(Root_Domain, "Close Game"))
                           : nullptr);

  if (close_running_game) {
    label = reinterpret_cast<MonoString *>(close_label.get());
    messageId = nullptr;
  }

  if (id_string.starts_with("MENU_ID_DEBUG_"))
    return;

  if (id_string == "MENU_ID_SAVE_DATA_MANAGEMENT_PS4_MANUAL" ||
      id_string == "MENU_ID_SAVE_DATA_MANAGEMENT_PS5_AUTO" ||
      id_string == "MENU_ID_INTELLECTUAL_PROPERTY_NOTICES")
    return;

  std::string folder_title;

  switch (folder_menu_step(title, &folder_title)) {
  case FolderMenuStep::Start: {
    MonoRoot array_root(array);
    MonoRoot no_action(
        reinterpret_cast<MonoObject *>(mono_string_new(Root_Domain, "")));
    MonoString *action = reinterpret_cast<MonoString *>(no_action.get());
    std::string suffix = "&titleid=" + folder_title;

    add_option_entry(inst, array, "MENU_ID_FOLDER_EDIT", "★ Edit Folder",
                     std::string(NAME) + "?FolderEdit" + suffix, action,
                     nullptr, true);

    add_option_entry(inst, array, "MENU_ID_FOLDER_RENAME", "★ Rename Folder",
                     std::string(NAME) + "?FolderRename" + suffix, action,
                     nullptr, true);
    add_option_entry(inst, array, "MENU_ID_FOLDER_DELETE", "★ Delete Folder",
                     std::string(NAME) + "?FolderDelete" + suffix, action,
                     nullptr, true);

    return;
  }
  case FolderMenuStep::Drop:
    return;
  case FolderMenuStep::None:
    break;
  }

  if (id_string == "MENU_ID_CHECK_PATCH") {
    MonoRoot array_root(array), sub_root(subMenu);
    MonoRoot action_root(reinterpret_cast<MonoObject *>(actionId));

    add_option_entry(inst, array, "MENU_ID_CHEATS",
                     "★ " + std::string(NAME_SYM) + " Cheats",
                     std::string(NAME) + "?Cheats", actionId, subMenu, enable);

    if (!title.empty() && app_tid() != title) {
      add_option_entry(inst, array, "MENU_ID_REMOVE_UPDATE", "★ Delete Update",
                       "psappinst:pat-uninstall?titleid=" + title, actionId,
                       subMenu, enable);
    }

    if (!title.empty() && home_folders_active())
      for (const FolderOption &option : folder_options(title))
        add_option_entry(inst, array, option.id.c_str(), option.label,
                         option.url, actionId, subMenu, true);

    return;
  }

  if (id_string == "MENU_ID_GAME_DATA_MANAGEMENT" &&
      (title.starts_with("CUSA") || title.starts_with("PPSA"))) {
    MonoRoot array_root(array), sub_root(subMenu);
    MonoRoot action_root(reinterpret_cast<MonoObject *>(actionId));

    add_option_entry(inst, array, "MENU_ID_GAME_HUB", "Go to Game Hub",
                     "psgamehub:main?titleId=" + title, actionId, subMenu,
                     enable);
  }

  createJson_orig(inst, array, id, label, actionUrl, actionId, messageId,
                  subMenu, enable);
}

#endif
