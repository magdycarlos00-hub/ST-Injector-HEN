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

#include "log.h"
#include "system.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "hooks_internal.h"
#include "shellui_hooks.h"
#include "ui.h"
#include "utilities.h"

#ifdef __ORBIS__

static constexpr const char *psn_icons[] = {
    "SystemAreaIconFriend", "SystemAreaIconEvents", "SystemAreaIconMail",
    "SystemAreaIconParty", "SystemAreaIconCommunity"};

static constexpr const char *psn_titles[] = {"NPXS20979", "NPXS20108",
                                             "NPXS20105", "NPXS20120"};

static uint32_t saved_icons[16];

static uint32_t saved_closed[16];
static unsigned saved_count, saved_closed_count;
static int psn_applied = -1;

static int list_count(MonoObject *list) {
  MonoObject *boxed =
      list ? get_property_object(mono_object_get_class(list), list, "Count")
           : nullptr;

  return boxed ? *(int *)mono_object_unbox(boxed) : 0;
}

static MonoObject *list_item(MonoObject *list, int index) {
  void *args[] = {&index};

  return call_method(list, "get_Item", 1, args);
}

static bool list_has(MonoObject *list, MonoObject *item) {
  void *args[] = {item};
  MonoObject *found = call_method(list, "Contains", 1, args);

  return found && *(bool *)mono_object_unbox(found);
}

static bool psn_icon(MonoObject *icon) {
  const char *name =
      icon ? mono_class_get_name(mono_object_get_class(icon)) : nullptr;

  for (const char *hidden : psn_icons)
    if (name && strcmp(name, hidden) == 0)
      return true;

  return false;
}

static MonoObject *icon_panel(MonoObject *icon) {
  return icon ? get_property_object(mono_object_get_class(icon), icon,
                                    "basePanel")
              : nullptr;
}

static void show_icon(MonoObject *icon, bool visible) {
  if (MonoObject *panel = icon_panel(icon))
    set_property_value(panel, "Visible", &visible);
}

static void forget_icons() {
  for (unsigned i = 0; i < saved_count; ++i)
    release_handle(&saved_icons[i]);

  for (unsigned i = 0; i < saved_closed_count; ++i)
    release_handle(&saved_closed[i]);

  saved_count = saved_closed_count = 0;
}

static MonoObject *system_area_panel() {
  MonoObject *manager =
      app_singleton("Sce.Vsh.ShellUI.TopMenu", "SystemAreaManager");

  return get_field_value(manager, "m_systemAreaPanel");
}

static unsigned hide_icons() {
  MonoObject *manager =
      app_singleton("Sce.Vsh.ShellUI.TopMenu", "SystemAreaManager");
  MonoRoot icons(get_field_value(system_area_panel(), "m_systemAreaIconList"));
  MonoRoot closed(get_field_value(manager, "m_closeIconDispList"));
  int count = list_count(icons.get());
  static bool described;

  if (!described) {
    std::string names;

    for (int i = 0; i < count && i < 16; ++i) {
      MonoObject *icon = list_item(icons.get(), i);

      names += i ? ", " : "";
      names += icon ? mono_class_get_name(mono_object_get_class(icon)) : "null";
    }

    hen_log(INFO, "[Home] Function area: manager %s, %d icon(s): %s",
            manager ? "found" : "missing", count, names.c_str());
    described = true;
  }

  if (count < 2 || count > 16)
    return 0;

  bool present = false;

  for (int i = 0; i < count; ++i)
    present = present || psn_icon(list_item(icons.get(), i));

  if (!present)
    return 0;

  forget_icons();

  for (int i = 0; i < count; ++i)
    saved_icons[saved_count++] =
        mono_gchandle_new(list_item(icons.get(), i), 0);

  for (int i = 0, n = list_count(closed.get()); i < n && i < 16; ++i)
    saved_closed[saved_closed_count++] =
        mono_gchandle_new(list_item(closed.get(), i), 0);

  unsigned removed = 0;

  for (unsigned i = 0; i < saved_count; ++i) {
    MonoObject *icon = handle_target(saved_icons[i]);

    if (!psn_icon(icon))
      continue;

    void *args[] = {icon};

    call_method(icons.get(), "Remove", 1, args);

    if (closed.get() && list_has(closed.get(), icon))
      call_method(closed.get(), "Remove", 1, args);

    show_icon(icon, false);
    removed++;
  }

  return removed;
}

static void restore_icons() {
  MonoObject *manager =
      app_singleton("Sce.Vsh.ShellUI.TopMenu", "SystemAreaManager");
  MonoRoot icons(get_field_value(system_area_panel(), "m_systemAreaIconList"));
  MonoRoot closed(get_field_value(manager, "m_closeIconDispList"));

  if (icons.get() && saved_count) {
    call_method(icons.get(), "Clear", 0);

    for (unsigned i = 0; i < saved_count; ++i) {
      MonoObject *icon = handle_target(saved_icons[i]);
      void *args[] = {icon};

      if (!icon)
        continue;

      call_method(icons.get(), "Add", 1, args);
      show_icon(icon, true);
    }
  }

  if (closed.get() && saved_closed_count) {
    call_method(closed.get(), "Clear", 0);

    for (unsigned i = 0; i < saved_closed_count; ++i)
      if (MonoObject *icon = handle_target(saved_closed[i])) {
        void *args[] = {icon};

        call_method(closed.get(), "Add", 1, args);
      }
  }

  forget_icons();
}

static void reload_home_rows() {
  MonoRoot manager(
      app_singleton("Sce.Vsh.ShellUI.TopMenu", "ContentsAreaManager"));
  MonoObject *scene =
      manager.get() ? get_field_value(manager.get(), "m_scene") : nullptr;
  auto *lists =
      scene ? (MonoArray *)get_field_value(scene, "m_contentsList") : nullptr;

  if (!lists)
    return;

  MonoRoot lists_root((MonoObject *)lists);

  for (uintptr_t i = 0; i < mono_array_length(lists); i++)
    if (MonoObject *list = mono_array_get(lists, MonoObject *, i))
      call_method(list, "ReloadItemSource", 0, nullptr);
}

unsigned home_where_hook, home_where_old_hook;

static MonoString *hide_psn_titles(MonoString *clause) {
  if (!clause || !(shellui_options() & SHELLUI_OPTION_HIDE_PSN))
    return clause;

  std::string text = Mono_to_String(clause);

  if (text.find("(dispLocation & 1) <> 0") == std::string::npos)
    return clause;

  text += " and (titleId not in (";

  for (const char *title : psn_titles)
    text += std::string(title == psn_titles[0] ? "'" : ", '") + title + "'";

  text += ")) and not (titleId like 'NPXS%' and (titleName like '%PS Plus%' "
          "or titleName like '%PlayStation%Plus%')) ";
  return mono_string_new(Root_Domain, text.c_str());
}

MonoString *home_where_detour(MonoObject *accessor, MonoObject *binds) {
  MonoHookScope active;

  return hide_psn_titles(
      original<MonoString *(*)(MonoObject *, MonoObject *)>(home_where_hook)(
          accessor, binds));
}

MonoString *home_where_old_detour(MonoObject *accessor) {
  MonoHookScope active;

  return hide_psn_titles(
      original<MonoString *(*)(MonoObject *)>(home_where_old_hook)(accessor));
}

unsigned offline_panel_hook;

void offline_panel_detour(MonoObject *plugin, MonoString *message) {
  MonoHookScope active;

  if (shellui_options() & SHELLUI_OPTION_HIDE_PSN)
    return;

  original<void (*)(MonoObject *, MonoString *)>(offline_panel_hook)(plugin,
                                                                     message);
}

unsigned settings_row_hook;

void settings_row_detour(MonoObject *list, MonoObject *element) {
  MonoHookScope active;
  static const char *const hidden[] = {"button_select_friends",
                                       "id_menu_online", "id_menu_autoupload",
                                       "data_transfer"};

  if (element && (shellui_options() & SHELLUI_OPTION_HIDE_PSN)) {
    const std::string id = get_property_value(element, "Id");

    for (const char *row : hidden)
      if (id == row)
        return;
  }

  original<void (*)(MonoObject *, MonoObject *)>(settings_row_hook)(list,
                                                                    element);
}

static bool psn_menu_type(MonoObject *item) {
  MonoClass *klass = item ? find_property_class(item, "MainMenuType") : nullptr;

  if (!klass)
    return false;

  switch (Get_Property<int>(klass, item, "MainMenuType")) {
  case 4:
  case 8:
  case 11:
  case 12:
  case 13:
  case 22:
    return true;
  }

  return false;
}

unsigned drop_psn_menu_items(MonoObject *list) {
  if (!list || !(shellui_options() & SHELLUI_OPTION_HIDE_PSN))
    return 0;

  auto *klass = mono_object_get_class(list);
  auto *remove = find_method(klass, "RemoveAt", 1);
  int count = Get_Property<int>(klass, list, "Count");
  unsigned dropped = 0;

  if (!remove || count < 1 || count > 64)
    return 0;

  for (int i = count - 1; i >= 0; --i) {
    void *index[] = {&i};
    MonoRoot item(call_method(list, "get_Item", 1, index));
    MonoClass *custom =
        item.get() ? find_property_class(item.get(), "MainMenuData") : nullptr;
    MonoRoot data(custom
                      ? get_property_object(custom, item.get(), "MainMenuData")
                      : nullptr);
    int ok = 0;

    if (!psn_menu_type(custom ? data.get() : item.get()))
      continue;

    invoke_managed(remove, list, index, &ok);

    if (ok)
      dropped++;
  }

  return dropped;
}

unsigned quick_menu_items_hook;

void quick_menu_items_detour(MonoObject *panel) {
  MonoHookScope active;
  MonoRoot keep(panel);

  original<void (*)(MonoObject *)>(quick_menu_items_hook)(panel);

  if (!(shellui_options() & SHELLUI_OPTION_HIDE_PSN))
    return;

  MonoRoot list(get_field_value(panel, "m_currentMenuData"));
  MonoRoot view(get_field_value(panel, "m_listPanel"));
  MonoClass *bound =
      view.get() ? find_property_class(view.get(), "FormattedBindingData")
                 : nullptr;
  MonoRoot rows(
      bound ? get_property_object(bound, view.get(), "FormattedBindingData")
            : nullptr);

  if (!list.get()) {
    hen_log(WARN, "[QuickMenu] Menu Items has no list after setup");
    return;
  }

  auto *klass = mono_object_get_class(list.get());
  auto *remove = find_method(klass, "RemoveAt", 1);
  int count = Get_Property<int>(klass, list.get(), "Count");
  auto *row_class = rows.get() ? mono_object_get_class(rows.get()) : nullptr;
  auto *row_remove =
      row_class ? find_method(row_class, "RemoveAt", 1) : nullptr;
  int row_count =
      row_class ? Get_Property<int>(row_class, rows.get(), "Count") : -1;
  unsigned dropped = 0;

  if (!remove || count < 1 || count > 64 || !row_remove || row_count != count) {
    hen_log(WARN, "[QuickMenu] Menu Items left as is: %d item(s), %d row(s)",
            count, row_count);
    return;
  }

  for (int i = count - 1; i >= 0; --i) {
    void *index[] = {&i};
    MonoRoot item(call_method(list.get(), "get_Item", 1, index));
    MonoClass *custom =
        item.get() ? find_property_class(item.get(), "MainMenuData") : nullptr;
    MonoRoot data(custom
                      ? get_property_object(custom, item.get(), "MainMenuData")
                      : nullptr);
    int ok = 0;

    if (!psn_menu_type(data.get()))
      continue;

    invoke_managed(row_remove, rows.get(), index, &ok);

    if (ok)
      invoke_managed(remove, list.get(), index, &ok);

    if (ok)
      dropped++;
  }

  hen_log(INFO, "[QuickMenu] Left out %u of %d Menu Items row(s)", dropped,
          count);
}

unsigned library_focus_hook, library_area_hook, library_add_hook;

void library_add_detour(MonoObject *panel, int type) {
  MonoHookScope active;

  if ((shellui_options() & SHELLUI_OPTION_HIDE_PSN) && type >= 7 && type <= 9)
    return;

  original<void (*)(MonoObject *, int)>(library_add_hook)(panel, type);
}

static void strip_library_filters(MonoObject *panel) {
  static bool described;

  if (!panel || !(shellui_options() & SHELLUI_OPTION_HIDE_PSN))
    return;

  auto *klass = mono_object_get_class(panel);
  MonoRoot data(get_field_value(panel, "m_dataList"));
  MonoClass *tabs_owner = find_property_class(panel, "TabItems");
  MonoRoot tabs(tabs_owner ? get_property_object(tabs_owner, panel, "TabItems")
                           : nullptr);
  MonoClass *data_class =
      data.get() ? mono_object_get_class(data.get()) : nullptr;
  MonoClass *tab_class =
      tabs.get() ? mono_object_get_class(tabs.get()) : nullptr;
  auto *remove = data_class ? find_method(data_class, "RemoveAt", 1) : nullptr;
  auto *remove_tab =
      tab_class ? find_method(tab_class, "RemoveAt", 1) : nullptr;
  const int count =
      data_class ? Get_Property<int>(data_class, data.get(), "Count") : -1;
  const int tab_count = tab_class && find_property_class(tabs.get(), "Count")
                            ? Get_Property<int>(tab_class, tabs.get(), "Count")
                            : -1;

  if (!described) {
    described = true;
    hen_log(INFO,
            "[Home] Library side list %s: %d data row(s), %s with %d "
            "tab item(s), removal %s",
            mono_class_get_name(klass), count,
            tab_class ? mono_class_get_name(tab_class) : "no tab items",
            tab_count, remove && remove_tab ? "available" : "missing");
  }

  if (!remove || !remove_tab || count < 1 || count > 32 || tab_count != count)
    return;

  unsigned dropped = 0;

  for (int i = count - 1; i >= 0; --i) {
    void *index[] = {&i};
    MonoRoot item(call_method(data.get(), "get_Item", 1, index));
    MonoClass *typed =
        item.get() ? find_property_class(item.get(), "FilterType") : nullptr;
    const int type =
        typed ? Get_Property<int>(typed, item.get(), "FilterType") : -1;
    int ok = 0;

    if (type < 7 || type > 9)
      continue;

    invoke_managed(remove, data.get(), index, &ok);

    if (ok)
      invoke_managed(remove_tab, tabs.get(), index, &ok);

    if (ok)
      dropped++;
  }

  if (dropped)
    hen_log(INFO, "[Home] Library side list: left out %u PSN row(s)", dropped);
}

void library_focus_detour(MonoObject *panel, bool focus) {
  MonoHookScope active;
  MonoRoot keep(panel);

  original<void (*)(MonoObject *, bool)>(library_focus_hook)(panel, focus);
  strip_library_filters(panel);
}

void library_area_detour(MonoObject *panel, void *area, void *focus,
                         void *animate) {
  MonoHookScope active;
  MonoRoot keep(panel);

  original<void (*)(MonoObject *, void *, void *, void *)>(library_area_hook)(
      panel, area, focus, animate);
  strip_library_filters(panel);
}

static void show_sign_in_banner(bool visible) {
  MonoObject *manager =
      app_singleton("Sce.Vsh.ShellUI.TopMenu", "LiveAreaManager");
  MonoObject *scene = get_field_value(manager, "m_scene");

  MonoObject *panel = get_field_value(scene, "m_offlinePanel");

  if (!panel)
    return;

  set_property_value(panel, "Visible", &visible);

  for (const char *part : {"m_icon", "m_message"})
    if (MonoObject *widget = get_field_value(panel, part))
      set_property_value(widget, "Visible", &visible);
}

void update_psn_tiles(bool hide) {
  if (hide || psn_applied > 0)
    show_sign_in_banner(!hide);

  if (psn_applied == (int)hide) {
    if (hide && hide_icons())
      hen_log(INFO, "[Home] Function area rebuilt; hid its PSN icons again");

    return;
  }

  if (!hide && psn_applied < 0) {
    psn_applied = 0;
    return;
  }

  unsigned icons = 0;

  if (hide)
    icons = hide_icons();
  else
    restore_icons();

  reload_home_rows();

  psn_applied = hide;
  if (hide)
    hen_log(INFO, "[Home] Enabled PSN filtering; hid %u function area icon(s)",
            icons);
  else
    hen_log(INFO, "[Home] Disabled PSN filtering");
}

#endif
