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

#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "hooks_internal.h"
#include "shellui_hooks.h"
#include "ui.h"
#include "utilities.h"

#include <cmath>

#ifdef __ORBIS__

static constexpr char quickmenu_namespace[] = "Sce.Vsh.ShellUI.QuickMenu";
static constexpr char quickmenu_id[] = "nexhen_quickmenu";

struct QuickMenuEntry {
  const char *id, *title, *section, *page;
};

static constexpr QuickMenuEntry quickmenu_entries[] = {
    {"nexhen_quickmenu_toolbox", "Toolbox", "toolbox", "id_nexhen_toolbox"},
    {"nexhen_quickmenu_payloads", "Payloads", "payloads", "id_payloads"},
    {"nexhen_quickmenu_plugins", "Plugins", "plugins", "id_plugins"},
    {"nexhen_quickmenu_cheats", "Cheats", "cheats", "id_cheats"},
    {"nexhen_quickmenu_pkg", "Package Installer", "pkg", "id_pkg_installer"},
    {"nexhen_quickmenu_config", "Configuration", "config", "id_config"},
};

static unsigned quickmenu_list_hook, quickmenu_submenu_hook;
static unsigned quickmenu_select_hook, quickmenu_text_hook;
static bool quickmenu_enabled;
static int quickmenu_customize_type, quickmenu_separator_type = -1;
static uint32_t quickmenu_panel;
static const QuickMenuEntry *quickmenu_pending;
static unsigned quickmenu_close_frames;
static MonoClass *quickmenu_data_class, *quickmenu_main_data_class;

const char *toolbox_page(const std::string &section) {
  for (const auto &entry : quickmenu_entries)
    if (section == entry.section)
      return entry.page;

  return "id_nexhen_toolbox";
}

static bool quick_menu_toolbox_focused(MonoObject *panel) {
  MonoRoot data(call_method(panel, "get_FocusedData", 0));

  return get_property_value(data.get(), "MsgId") == quickmenu_id;
}

static MonoString *quick_menu_text_detour(MonoString *prefix, MonoString *id) {
  MonoHookScope active;

  if (!stopping()) {
    auto name = Mono_to_String(id);

    if (name == quickmenu_id)
      return mono_string_new(Root_Domain, NAME_SYM);

    for (const auto &entry : quickmenu_entries)
      if (name == entry.id)
        return mono_string_new(Root_Domain, entry.title);
  }

  return original<MonoString *(*)(MonoString *, MonoString *)>(
      quickmenu_text_hook)(prefix, id);
}

static MonoObject *quick_menu_list_detour(MonoObject *instance) {
  MonoHookScope active;
  MonoRoot panel(instance);
  MonoRoot list(original<MonoObject *(*)(MonoObject *)>(quickmenu_list_hook)(
      panel.get()));

  if (stopping() || !list.get())
    return list.get();

  drop_psn_menu_items(list.get());

  auto *klass = mono_object_get_class(list.get());
  int count = Get_Property<int>(klass, list.get(), "Count");

  if (count < 1 || count > 64)
    return list.get();

  int place = 0;

  for (int i = 0; i < count; ++i) {
    void *index[] = {&i};
    MonoRoot item(call_method(list.get(), "get_Item", 1, index));

    if (!item.get())
      continue;

    if (get_property_value(item.get(), "MsgId") == quickmenu_id)
      return list.get();

    if (Get_Property<int>(mono_object_get_class(item.get()), item.get(),
                          "MainMenuType") == quickmenu_separator_type) {
      place = i;
      break;
    }
  }

  for (int i = 0; i < count; ++i) {
    void *index[] = {&i};
    MonoRoot item(call_method(list.get(), "get_Item", 1, index));

    if (!item.get())
      continue;

    if (get_property_value(item.get(), "MsgId") == quickmenu_id)
      return list.get();

    if (Get_Property<int>(mono_object_get_class(item.get()), item.get(),
                          "MainMenuType") != quickmenu_customize_type)
      continue;

    MonoRoot copy(new_object(quickmenu_main_data_class));
    MonoRoot id((MonoObject *)mono_string_new(Root_Domain, quickmenu_id));
    MonoRoot icon((MonoObject *)mono_string_new(Root_Domain, LOGO_URI));

    if (!copy.get() || !id.get() || !icon.get())
      break;

    int ok = 0;
    void *ctor_args[] = {item.get()};

    invoke_managed(find_method(quickmenu_main_data_class, ".ctor", 1),
                   copy.get(), ctor_args, &ok);

    if (!ok || !set_property_value(copy.get(), "MsgId", id.get()) ||
        !set_property_value(copy.get(), "IconPath", icon.get()) ||
        !set_property_value(copy.get(), "DefaultIconPath", icon.get()) ||
        !set_property_value(copy.get(), "InfoMsgId", nullptr) ||
        !set_property_value(copy.get(), "SelectedAction", nullptr))
      break;

    void *insert_args[] = {&place, copy.get()};

    invoke_managed(find_method(klass, "Insert", 2), list.get(), insert_args,
                   &ok);

    if (ok) {
      release_handle(&quickmenu_panel);
      quickmenu_panel = mono_gchandle_new(panel.get(), 0);
    }

    break;
  }

  return list.get();
}

static MonoObject *quick_menu_submenu_detour(MonoObject *instance) {
  MonoHookScope active;
  MonoRoot panel(instance);
  MonoRoot list(original<MonoObject *(*)(MonoObject *)>(quickmenu_submenu_hook)(
      panel.get()));

  if (stopping() || !list.get())
    return list.get();

  MonoRoot parent(call_method(panel.get(), "get_ParentMenu", 0));

  if (!quick_menu_toolbox_focused(parent.get()))
    return list.get();

  auto *klass = mono_object_get_class(list.get());

  uint32_t rows[sizeof(quickmenu_entries) / sizeof(*quickmenu_entries)]{};
  bool ready = true;

  for (unsigned i = 0; i < sizeof(rows) / sizeof(*rows); ++i) {
    MonoRoot row(new_object(quickmenu_data_class));
    MonoRoot id(
        (MonoObject *)mono_string_new(Root_Domain, quickmenu_entries[i].id));
    MonoRoot icon((MonoObject *)mono_string_new(Root_Domain, LOGO_URI));
    int ok = 0;
    void *args[] = {id.get(), icon.get(), icon.get()};

    if (row.get() && id.get() && icon.get())
      invoke_managed(find_method(quickmenu_data_class, ".ctor", 3), row.get(),
                     args, &ok);

    if (!ok || !(rows[i] = mono_gchandle_new(row.get(), 0))) {
      ready = false;
      break;
    }
  }

  int ok = 0;
  auto *add = find_method(klass, "Add", 1);

  if (ready && add)
    invoke_managed(find_method(klass, "Clear", 0), list.get(), nullptr, &ok);

  if (ok) {
    for (auto handle : rows) {
      void *args[] = {handle_target(handle)};

      invoke_managed(add, list.get(), args, &ok);

      if (!ok)
        break;
    }
  }

  for (auto &handle : rows)
    release_handle(&handle);

  if (!ok) {
    hen_log(ERROR, "[QuickMenu] Submenu construction failed");
    return original<MonoObject *(*)(MonoObject *)>(quickmenu_submenu_hook)(
        panel.get());
  }

  return list.get();
}

static bool quick_menu_selected_detour(MonoObject *instance) {
  MonoHookScope active;

  if (!stopping()) {
    MonoRoot item(instance);
    auto id = get_property_value(item.get(), "MsgId");

    for (const auto &entry : quickmenu_entries) {
      if (id != entry.id)
        continue;

      if (!quickmenu_pending) {
        quickmenu_pending = &entry;
        quickmenu_close_frames = 0;
      }

      return true;
    }
  }

  return original<bool (*)(MonoObject *)>(quickmenu_select_hook)(instance);
}

static bool close_quick_menu(MonoObject *manager) {
  if (!manager)
    return false;

  auto *klass = mono_object_get_class(manager);
  int ok = 0;
  MonoRoot device(invoke_managed(property_accessor(klass, "DeviceId", false),
                                 manager, nullptr, &ok));

  if (!ok || !device.get())
    return false;

  int64_t id = MonoResult<int64_t>(device.get());
  void *args[] = {&id};

  invoke_managed(find_method(klass, "CloseByDeviceId", 1), manager, args, &ok);

  return ok;
}

void update_quick_menu() {
  if (!quickmenu_enabled || !quickmenu_pending)
    return;

  MonoRoot manager(app_singleton(quickmenu_namespace, "MenuManager"));

  if (!quickmenu_close_frames) {
    if (!close_quick_menu(manager.get())) {
      quickmenu_pending = nullptr;
      hen_log(ERROR, "[QuickMenu] Could not close menu");
      return;
    }

    ++quickmenu_close_frames;
    return;
  }

  if (!manager.get() ||
      Get_Property<bool>(mono_object_get_class(manager.get()), manager.get(),
                         "Opened") ||
      MonoResult<bool>(get_field_value(manager.get(), "m_closing"))) {
    if (++quickmenu_close_frames > 180) {
      quickmenu_pending = nullptr;
      hen_log(ERROR, "[QuickMenu] Close timed out; settings launch cancelled");
    }

    return;
  }

  char uri[192];

  snprintf(uri, sizeof(uri),
           "pssettings:play?mode=settings&function=nexhen_toolbox&section=%s",
           quickmenu_pending->section);
  quickmenu_pending = nullptr;

  MonoRoot link((MonoObject *)mono_string_new(Root_Domain, uri));
  bool ok =
      link.get() && boot_and_add((MonoString *)link.get(), nullptr, nullptr);

  if (!ok)
    hen_log(FAIL, "[QuickMenu] Settings launch failed");
}

void refresh_quick_menu(bool remove) {
  if (!quickmenu_enabled)
    return;

  MonoRoot manager(app_singleton(quickmenu_namespace, "MenuManager"));
  MonoRoot panel(get_field_value(manager.get(), "m_mainMenuPanelBase"));

  if (remove) {
    quickmenu_pending = nullptr;

    if (quick_menu_toolbox_focused(panel.get()))
      close_quick_menu(manager.get());
  }

  if (panel.get() &&
      !strcmp(mono_class_get_name(mono_object_get_class(panel.get())),
              "MainMenuPanel") &&
      (remove || panel.get() != handle_target(quickmenu_panel))) {
    bool animate = false;
    void *args[] = {&animate};

    call_method(panel.get(), "UpdateMenuItem", 1, args);

    if (remove)
      call_method(panel.get(), "ClearResumeData", 0);

    release_handle(&quickmenu_panel);

    if (!remove)
      quickmenu_panel = mono_gchandle_new(panel.get(), 0);
  }

  if (remove || !panel.get())
    release_handle(&quickmenu_panel);
}

void queue_quick_menu_hooks() {
  quickmenu_enabled = false;

  auto klass = [](const char *name) {
    return mono_class_from_name(AppSystem_img, quickmenu_namespace, name);
  };

  quickmenu_data_class = klass("BasicMenuData");
  quickmenu_main_data_class = klass("MainMenuData");

  auto *manager = klass("MenuManager");
  auto *type = klass("MainMenuType");
  auto *customize =
      type ? mono_class_get_field_from_name(type, "Customize") : nullptr;
  MonoRoot value(
      customize ? mono_field_get_value_object(Root_Domain, customize, nullptr)
                : nullptr);

  if (!value.get() || !find_method(quickmenu_data_class, ".ctor", 3) ||
      !find_method(quickmenu_main_data_class, ".ctor", 1) ||
      !find_method(manager, "CloseByDeviceId", 1) ||
      !property_accessor(manager, "DeviceId", false) ||
      !property_accessor(manager, "Opened", false) ||
      !mono_class_get_field_from_name(manager, "m_closing") ||
      !mono_class_get_field_from_name(manager, "m_mainMenuPanelBase") ||
      !property_accessor(klass("MenuPanelBase"), "ParentMenu", false) ||
      !property_accessor(klass("MenuPanelBase"), "FocusedData", false) ||
      !find_method(klass("BasicMenuPanel"), "UpdateMenuItem", 1) ||
      !find_method(klass("MainMenuPanel"), "ClearResumeData", 0)) {
    hen_log(WARN, "[QuickMenu] Required menu API unavailable");
    return;
  }

  quickmenu_customize_type = MonoResult<int>(value.get());

  auto *separator = mono_class_get_field_from_name(type, "Separator");
  MonoRoot separator_value(
      separator ? mono_field_get_value_object(Root_Domain, separator, nullptr)
                : nullptr);

  quickmenu_separator_type =
      separator_value.get() ? MonoResult<int>(separator_value.get()) : -1;

  unsigned begin = api->feature_count;
  bool ok = add_feature(AppSystem_img, quickmenu_namespace, "MainMenuPanel",
                        "CreateNormalMenuItemList", 0,
                        (void *)&quick_menu_list_detour, &quickmenu_list_hook);

  ok &= add_feature(AppSystem_img, quickmenu_namespace, "CustomMenuPanel",
                    "CreateMenuItemList", 0, (void *)&quick_menu_submenu_detour,
                    &quickmenu_submenu_hook);
  ok &= add_feature(AppSystem_img, quickmenu_namespace, "BasicMenuData",
                    "OnSelected", 0, (void *)&quick_menu_selected_detour,
                    &quickmenu_select_hook);

  ok &= add_feature(AppSystem_img, quickmenu_namespace, "ResourceAccessor",
                    "LoadTextAsset", 2, (void *)&quick_menu_text_detour,
                    &quickmenu_text_hook);

  if (!ok)
    api->feature_count = begin;

  quickmenu_enabled = ok;
  if (!ok)
    hen_log(WARN, "[QuickMenu] Incomplete hook set; leaving menu unchanged");
}

#endif
