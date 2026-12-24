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
#include "payload.h"
#include "system.h"
#include "system_includes.h"

#include "xml.h"

#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "helpers.h"
#include "nav_patch.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "ui.h"
#include "utilities.h"

#include <cmath>
#include <sys/syscall.h>

#ifdef __ORBIS__

constexpr int kPadSquare = 0x10;
constexpr int kPadTriangle = 0x20;
constexpr int kPadL1 = 0x400;
constexpr int kPadR1 = 0x800;

static std::vector<std::string> page_field_ids(MonoObject *page,
                                               const char *field) {
  std::vector<std::string> ids;
  MonoRoot items(get_field_value(page, field));

  if (!items.get())
    return ids;

  int count = MonoResult<int>(call_method(items.get(), "get_Count", 0));

  for (int i = 0; i < count && i < 256; ++i) {
    void *args[] = {&i};
    MonoRoot child(call_method(items.get(), "get_Item", 1, args));

    if (child.get())
      ids.push_back(get_property_value(child.get(), "Id"));
  }

  return ids;
}

static std::vector<std::string> page_row_ids(MonoObject *page) {
  return page_field_ids(page, "listItems");
}

static bool movable_row(const std::string &id) {
  std::string prefix, key;

  return payload_row_key(id, prefix, key) || overlay_row_number(id) >= 0;
}

static std::vector<std::string> live_payload_rows(MonoObject *element) {
  std::vector<std::string> ids;
  MonoRoot parent(
      get_property_object(mono_object_get_class(element), element, "Parent"));

  if (!parent.get()) {
    hen_log(WARN, "[Payload] Row has no parent page");
    return ids;
  }

  for (const auto &id : page_row_ids(parent.get()))
    if (movable_row(id))
      ids.push_back(id);

  return ids;
}

static bool queue_overlay_rows(const std::vector<std::string> &ids) {
  unsigned rows[overlay_row_count];
  unsigned seen = 0;

  if (ids.size() != overlay_row_count)
    return false;

  for (size_t i = 0; i < ids.size(); ++i) {
    int row = overlay_row_number(ids[i]);

    if (row < 0 || row >= (int)overlay_row_count || (seen & (1u << row)))
      return false;

    seen |= 1u << row;
    rows[i] = (unsigned)row;
  }

  queue_number(SHELLUI_NUMBER_ORDER, overlay_order_code(rows));

  return true;
}

static bool move_payload_row(MonoObject *manager, MonoObject *element,
                             const std::string &id, bool up) {
  if (!movable_row(id))
    return false;

  const bool overlay = overlay_row_number(id) >= 0;
  const auto rows = live_payload_rows(element);
  size_t index = rows.size();

  for (size_t i = 0; i < rows.size(); ++i)
    if (rows[i] == id) {
      index = i;
      break;
    }

  if (index == rows.size() || (up ? index == 0 : index + 1 >= rows.size()))
    return false;

  const std::string neighbour = rows[up ? index - 1 : index + 1];
  const char *place = up ? "InsertMenuItem" : "AddMenuItem";
  MonoClass *remove = find_method_class(manager, "RemoveMenuItem", 1);
  MonoClass *add = find_method_class(manager, place, 2);
  MonoRoot data(
      get_property_object(mono_object_get_class(element), element, "Data"));

  if (!remove || !add || !data.get()) {
    hen_log(WARN, "[Payload] Move unavailable: remove=%d %s=%d data=%d",
            remove != nullptr, place, add != nullptr, data.get() != nullptr);

    return false;
  }

  Invoke<void>(pui_img, remove, manager, "RemoveMenuItem",
               mono_string_new(Root_Domain, id.c_str()));
  Invoke<void>(pui_img, add, manager, place, data.get(),
               mono_string_new(Root_Domain, neighbour.c_str()));

  if (MonoClass *focus = find_method_class(manager, "FocusTo", 1))
    Invoke<void>(pui_img, focus, manager, "FocusTo",
                 mono_string_new(Root_Domain, id.c_str()));

  MonoClass *get = find_method_class(manager, "GetElement", 1);
  MonoRoot moved(
      get ? Invoke<MonoObject *>(pui_img, get, manager, "GetElement",
                                 mono_string_new(Root_Domain, id.c_str()))
          : nullptr);
  const auto after = moved.get() ? live_payload_rows(moved.get()) : rows;

  if (overlay) {
    const bool queued = queue_overlay_rows(after);

    if (!queued)
      hen_log(WARN, "[Overlay] Display order could not be queued");

    return true;
  }

  if (!queue_payload_order(after))
    hen_log(ERROR, "[Payload] Load order could not be queued");

  return true;
}

static MonoObject *static_field(MonoClass *klass, const char *name) {
  auto *field = klass ? mono_class_get_field_from_name(klass, name) : nullptr;

  return field ? mono_field_get_value_object(Root_Domain, field, nullptr)
               : nullptr;
}

static void set_scene_hint(MonoObject *scene, const char *key_name,
                           const char *text) {
  MonoRoot key(static_field(pui_class(pui_ui2, "FrameScene"), key_name));

  if (!key.get())
    return;

  void *get_args[] = {key.get()};
  MonoRoot current(call_method(scene, "GetExtendedProperty", 1, get_args));
  std::string shown;

  if (current.get() &&
      !strcmp(mono_class_get_name(mono_object_get_class(current.get())),
              "String"))
    shown = Mono_to_String(reinterpret_cast<MonoString *>(current.get()));

  if (shown == (text ? text : "") && (text || !current.get()))
    return;

  MonoRoot value(text ? (MonoObject *)mono_string_new(Root_Domain, text)
                      : nullptr);
  void *set_args[] = {key.get(), value.get()};
  int ok = 0;

  invoke_managed(
      find_method(mono_object_get_class(scene), "SetExtendedProperty", 2),
      scene, set_args, &ok);

  if (!ok)
    hen_log(WARN, "[Footer] %s %s FAILED", key_name, text ? text : "cleared");
}

static MonoObject *framed_scene(MonoObject *manager) {
  MonoRoot frame(get_property_object(mono_object_get_class(manager), manager,
                                     "FrameScene"));

  if (frame.get())
    if (MonoObject *target =
            get_property_object(mono_object_get_class(frame.get()), frame.get(),
                                "ExtendetPropertyTarget"))
      return target;

  return get_property_object(mono_object_get_class(manager), manager,
                             "CurrentScene");
}

static unsigned refresh_countdown;

void refresh_soon() { refresh_countdown = 90; }

static MonoObject *make_element_data(const ToolboxRow &row) {
  auto *base = mono_class_from_name(
      AppSystem_img, "Sce.Vsh.ShellUI.Settings.Core", "ElementData");
  auto *create = find_method(base, "Create", 1);

  if (!create)
    return nullptr;

  void *args[] = {mono_string_new(Root_Domain, row.tag.c_str())};
  MonoObject *data = invoke_managed(create, nullptr, args);

  if (!data)
    return nullptr;

  MonoRoot held(data);

  const std::pair<const char *, const std::string *> fields[] = {
      {"Id", &row.id},
      {"Title", &row.title},
      {"SecondTitle", &row.second_title},
      {"Icon", &row.icon},
      {"File", &row.file},
      {"Confirm", &row.confirm}};

  for (const auto &[property, value] : fields)
    if (!value->empty())
      set_property_value(data, property,
                         mono_string_new(Root_Domain, value->c_str()));

  return data;
}

static std::string current_page_id(MonoObject *manager) {
  MonoRoot history(call_method(manager, "GetPageHistory", 0));
  int depth = history.get()
                  ? MonoResult<int>(call_method(history.get(), "get_Count", 0))
                  : 0;

  if (depth <= 0)
    return {};

  int last = depth - 1;
  void *index_args[] = {&last};
  MonoRoot entry(call_method(history.get(), "get_Item", 1, index_args));
  auto *page_id = entry.get() ? get_field_value(entry.get(), "Id") : nullptr;

  return page_id ? Mono_to_String(reinterpret_cast<MonoString *>(page_id))
                 : std::string();
}

static void refresh_page_rows(MonoObject *manager) {
  const std::string page = current_page_id(manager);

  if (page.empty())
    return;

  std::vector<ToolboxRow> fresh;

  if (!toolbox_page_rows(page, fresh))
    return;

  MonoRoot scene(get_property_object(mono_object_get_class(manager), manager,
                                     "CurrentScene"));

  if (!scene.get())
    return;

  if (!get_field_value(scene.get(), "listItems")) {
    hen_log(WARN,
            "[Toolbox] Refresh: the current scene is not a settings page");
    return;
  }

  auto live = page_field_ids(scene.get(), "elements");

  if (live.empty())
    live = page_row_ids(scene.get());

  MonoClass *remove = find_method_class(manager, "RemoveMenuItem", 1);
  MonoClass *add = find_method_class(manager, "AddMenuItem", 2);
  MonoClass *insert = find_method_class(manager, "InsertMenuItem", 2);
  MonoClass *get = find_method_class(manager, "GetElement", 1);
  MonoClass *reset = find_method_class(manager, "ResetMenuItem", 1);

  if (!remove || !add || !insert || !get)
    return;

  auto shown = [&](const std::string &id) {
    if (std::find(live.begin(), live.end(), id) != live.end())
      return true;

    return Invoke<MonoObject *>(pui_img, get, manager, "GetElement",
                                mono_string_new(Root_Domain, id.c_str())) !=
           nullptr;
  };

  MonoRoot focused(call_method(manager, "GetFocusedMenuItem", 0));
  const std::string focus =
      focused.get() ? get_property_value(focused.get(), "Id") : std::string();
  unsigned dropped = 0, added = 0;
  std::string first_kept;

  for (const auto &id : live) {
    if (id.empty() || id[0] == '_')
      continue;

    bool wanted = false;

    for (const auto &row : fresh)
      wanted |= row.id == id;

    if (wanted) {
      if (first_kept.empty())
        first_kept = id;

      continue;
    }

    Invoke<void>(pui_img, remove, manager, "RemoveMenuItem",
                 mono_string_new(Root_Domain, id.c_str()));
    ++dropped;
  }

  std::string previous;

  for (const auto &row : fresh) {
    if (shown(row.id)) {
      MonoRoot element(
          Invoke<MonoObject *>(pui_img, get, manager, "GetElement",
                               mono_string_new(Root_Domain, row.id.c_str())));
      MonoRoot data(element.get() ? get_property_object(
                                        mono_object_get_class(element.get()),
                                        element.get(), "Data")
                                  : nullptr);

      if (data.get() &&
          (get_property_value(data.get(), "Title") != row.title ||
           get_property_value(data.get(), "SecondTitle") != row.second_title)) {
        set_property_value(data.get(), "Title",
                           mono_string_new(Root_Domain, row.title.c_str()));
        set_property_value(
            data.get(), "SecondTitle",
            mono_string_new(Root_Domain, row.second_title.c_str()));

        if (reset)
          Invoke<void>(pui_img, reset, manager, "ResetMenuItem",
                       mono_string_new(Root_Domain, row.id.c_str()));
      }
    } else if (row.tag == "toggle_switch" || row.tag == "label" ||
               row.tag == "button" || row.tag == "link") {
      MonoRoot data(make_element_data(row));

      if (data.get()) {
        if (previous.empty() && !first_kept.empty())
          Invoke<void>(pui_img, insert, manager, "InsertMenuItem", data.get(),
                       mono_string_new(Root_Domain, first_kept.c_str()));
        else
          Invoke<void>(pui_img, add, manager, "AddMenuItem", data.get(),
                       mono_string_new(Root_Domain, previous.c_str()));

        ++added;
      }
    } else {
      continue;
    }

    previous = row.id;

    if (first_kept.empty())
      first_kept = row.id;
  }

  const auto settled = page_row_ids(scene.get());
  std::vector<std::string> wanted_order;

  for (const auto &row : fresh)
    if (std::find(settled.begin(), settled.end(), row.id) != settled.end())
      wanted_order.push_back(row.id);

  unsigned reseated = 0;

  if (wanted_order.size() == settled.size() && wanted_order != settled)
    for (size_t i = 1; i < wanted_order.size(); ++i) {
      MonoRoot element(Invoke<MonoObject *>(
          pui_img, get, manager, "GetElement",
          mono_string_new(Root_Domain, wanted_order[i].c_str())));
      MonoRoot data(element.get() ? get_property_object(
                                        mono_object_get_class(element.get()),
                                        element.get(), "Data")
                                  : nullptr);

      if (!data.get())
        continue;

      Invoke<void>(pui_img, remove, manager, "RemoveMenuItem",
                   mono_string_new(Root_Domain, wanted_order[i].c_str()));
      Invoke<void>(pui_img, add, manager, "AddMenuItem", data.get(),
                   mono_string_new(Root_Domain, wanted_order[i - 1].c_str()));
      ++reseated;
    }

  if ((dropped || added || reseated) && !focus.empty())
    if (MonoClass *focus_to = find_method_class(manager, "FocusTo", 1)) {
      const auto final_rows = page_row_ids(scene.get());
      const std::string target = std::find(final_rows.begin(), final_rows.end(),
                                           focus) != final_rows.end()
                                     ? focus
                                 : final_rows.empty() ? std::string()
                                                      : final_rows.front();

      if (!target.empty())
        Invoke<void>(pui_img, focus_to, manager, "FocusTo",
                     mono_string_new(Root_Domain, target.c_str()));
    }
}

void sync_debug_row() {
  static constexpr const char *kRow = "id_nexhen_debug_settings";
  static unsigned ticks, checks, seen = ~0u;
  const unsigned wanted =
      shellui_number_value(SHELLUI_NUMBER_DEBUG_MENU) != SHELLUI_DEBUG_MENU_OFF;

  if (seen == ~0u)
    seen = wanted;

  if (wanted != seen) {
    seen = wanted;
    checks = 400;
  }

  if (!checks || ticks++ % 15)
    return;

  --checks;

  MonoRoot manager(app_singleton("Sce.Vsh.ShellUI.Settings.Core", "UIManager"));

  if (!manager.get())
    return;

  MonoRoot focused(call_method(manager.get(), "GetFocusedMenuItem", 0));

  if (!focused.get() ||
      !toolbox_root_row(get_property_value(focused.get(), "Id")))
    return;

  MonoClass *get = find_method_class(manager.get(), "GetElement", 1);
  MonoClass *remove = find_method_class(manager.get(), "RemoveMenuItem", 1);
  MonoClass *add = find_method_class(manager.get(), "AddMenuItem", 2);

  if (!get || !remove || !add)
    return;

  checks = 0;

  const bool shown =
      Invoke<MonoObject *>(pui_img, get, manager.get(), "GetElement",
                           mono_string_new(Root_Domain, kRow)) != nullptr;

  if (shown == (bool)wanted)
    return;

  if (!wanted) {
    Invoke<void>(pui_img, remove, manager.get(), "RemoveMenuItem",
                 mono_string_new(Root_Domain, kRow));
    return;
  }

  std::vector<ToolboxRow> rows;

  if (!toolbox_page_rows("id_nexhen_toolbox", rows, true))
    return;

  std::string previous;

  for (const auto &row : rows) {
    if (row.id != kRow) {
      previous = row.id;
      continue;
    }

    MonoRoot data(make_element_data(row));

    if (data.get() && !previous.empty()) {
      Invoke<void>(pui_img, add, manager.get(), "AddMenuItem", data.get(),
                   mono_string_new(Root_Domain, previous.c_str()));
    }

    return;
  }
}

static void sync_cheats_header(MonoObject *manager, MonoObject *framed) {
  MonoRoot page(get_property_object(mono_object_get_class(manager), manager,
                                    "CurrentScene"));
  const std::string id =
      page.get() ? get_property_value(page.get(), "Id") : std::string();

  if (id != "id_cheats" || page.get() != framed)
    return;

  const std::string title = cheat_page_title();

  if (get_property_value(page.get(), "Title") != title)
    set_property_value(page.get(), "Title",
                       mono_string_new(Root_Domain, title.c_str()));

  set_scene_hint(page.get(), "Title", title.c_str());
}

void sync_footer_hints() {
  static unsigned ticks;

  static unsigned cheats_seen;
  const unsigned cheats_now = cheat_catalogue_generation();

  if (cheats_now != cheats_seen) {
    cheats_seen = cheats_now;

    if (!refresh_countdown)
      refresh_countdown = 1;
  }

  bool refresh = false;

  if (refresh_countdown) {
    --refresh_countdown;
    refresh = refresh_countdown == 60 || refresh_countdown == 0;
  }

  if (!refresh && ticks++ % 15)
    return;

  MonoRoot manager(app_singleton("Sce.Vsh.ShellUI.Settings.Core", "UIManager"));

  if (!manager.get())
    return;

  if (refresh) {
    refresh_page_rows(manager.get());
    return;
  }

  static std::string shown;
  const std::string page = current_page_id(manager.get());

  static unsigned packages_seen;
  static auto next_package_scan = std::chrono::steady_clock::now();
  if (page == "id_pkg_installer" || page.starts_with(kPackagePagePrefix)) {
    const unsigned generation = package_catalogue_generation();
    if (packages_seen != generation) {
      packages_seen = generation;
      refresh_page_rows(manager.get());
    }
    const auto now = std::chrono::steady_clock::now();
    if (shown == page && now >= next_package_scan)
      request_storage_refresh();
    if (shown != page || now >= next_package_scan)
      next_package_scan = now + std::chrono::seconds(5);
  }

  if (page != shown) {
    shown = page;

    if (page == "id_pkg_installer" || page == "id_payload_list" ||
        page == "id_manager_payloads" || page == "id_auto_payloads" ||
        page == "id_plugins" || !page.rfind(kPackagePagePrefix, 0) ||
        !page.rfind(kPluginAutoPage, 0)) {
      request_storage_refresh();
      refresh_countdown = 90;
    }
  }

  MonoRoot scene(framed_scene(manager.get()));

  if (!scene.get())
    return;

  sync_qr_page(scene.get(), page);

  MonoRoot focused(call_method(manager.get(), "GetFocusedMenuItem", 0));
  std::string id =
      focused.get() ? get_property_value(focused.get(), "Id") : std::string();
  const bool wanted = movable_row(id);
  const bool cheats = page == "id_cheats";

  if (cheats)
    sync_cheats_header(manager.get(), scene.get());

  const bool tabs = cheats && cheat_tab_count() > 1;

  set_scene_hint(scene.get(), "Square",
                 queue_target(id).empty() ? nullptr : "Remove");
  set_scene_hint(scene.get(), "L1",
                 tabs     ? "Previous File"
                 : wanted ? "Move Up"
                          : nullptr);
  set_scene_hint(scene.get(), "R1",
                 tabs     ? "Next File"
                 : wanted ? "Move Down"
                          : nullptr);
}

void handle_pad_buttons() {
  static int previous;
  int down = read_pad_buttons_down();

  if (down == previous)
    return;

  previous = down;

  if (!(down & (kPadSquare | kPadTriangle | kPadL1 | kPadR1)) ||
      (down & kPadL1 && down & kPadR1))
    return;

  MonoRoot manager(app_singleton("Sce.Vsh.ShellUI.Settings.Core", "UIManager"));

  if (!manager.get())
    return;

  if (down & kPadSquare) {
    MonoRoot row(call_method(manager.get(), "GetFocusedMenuItem", 0));

    if (row.get() &&
        queue_package_removal(get_property_value(row.get(), "Id"))) {
      refresh_soon();
    }

    return;
  }

  if (down & kPadTriangle) {
    request_catalogue_refresh();
    refresh_countdown = 90;

    return;
  }

  const bool up = down & kPadL1;

  if (current_page_id(manager.get()) == "id_cheats") {
    if (step_cheat_tab(up ? -1 : 1)) {
      refresh_countdown = 1;
    }

    return;
  }

  MonoRoot focused(call_method(manager.get(), "GetFocusedMenuItem", 0));

  if (!focused.get()) {
    hen_log(WARN, "[Payload] No focused menu item to move");
    return;
  }

  const std::string id = get_property_value(focused.get(), "Id");

  move_payload_row(manager.get(), focused.get(), id, up);
}

void sync_setting_elements() {
  static unsigned package_ticks;

  if (!(package_ticks++ % 4))
    for (auto handle : package_elements) {
      MonoRoot element(handle_target(handle));

      if (!element.get())
        continue;

      std::string id = get_property_value(element.get(), "Id"), text;

      if (!package_element_text(id, text) || text.empty())
        continue;

      const char *property =
          id == "id_pkg_upload_hint" ? "Title" : "SecondTitle";

      if (get_property_value(element.get(), property) == text)
        continue;

      if (!set_property_value(element.get(), property,
                              mono_string_new(Root_Domain, text.c_str())))
        continue;

      MonoRoot manager(get_property_object(mono_object_get_class(element.get()),
                                           element.get(), "UIManager"));
      MonoRoot key(get_property_object(mono_object_get_class(element.get()),
                                       element.get(), "Id"));
      void *args[] = {key.get()};

      if (manager.get() && key.get())
        call_method(manager.get(), "ResetMenuItem", 1, args);
    }

  for (auto handle : payload_elements) {
    MonoRoot element(handle_target(handle));

    if (!element.get())
      continue;

    const std::string row = get_property_value(element.get(), "Id");
    bool enabled, changed = false;

    if (payload_toggle_value(row, enabled)) {
      const char *value = enabled ? "1" : "0";

      if (get_property_value(element.get(), "Value") != value) {
        set_property_value(element.get(), "Value",
                           mono_string_new(Root_Domain, value));
        changed = true;
      }
    }

    std::string title;

    if (payload_row_title(row, title) &&
        get_property_value(element.get(), "Title") != title &&
        set_property_value(element.get(), "Title",
                           mono_string_new(Root_Domain, title.c_str())))
      changed = true;

    if (!changed)
      continue;

    MonoRoot manager(get_property_object(mono_object_get_class(element.get()),
                                         element.get(), "UIManager"));
    MonoRoot id(get_property_object(mono_object_get_class(element.get()),
                                    element.get(), "Id"));
    void *args[] = {id.get()};

    if (manager.get() && id.get())
      call_method(manager.get(), "ResetMenuItem", 1, args);
  }

  static long elfldr_checked;
  const long now = uptime_ms();

  if (!(shellui_options() & SHELLUI_OPTION_ELFLDR) &&
      now - elfldr_checked >= 2000) {
    elfldr_checked = now;

    if (port_open(ELFLDR_PORT)) {
      queue_setting(SHELLUI_OPTION_ELFLDR, true);
    }
  }

  for (unsigned i = 0; i < SHELLUI_SETTING_COUNT; ++i) {
    MonoRoot element(handle_target(setting_elements[i]));

    if (!element.get())
      continue;

    const uint64_t bit = shellui_settings[i].bit;
    const char *value = (shellui_options() & bit) ? "1" : "0";
    const bool fresh = setting_fresh[i];

    setting_fresh[i] = false;

    if (!fresh && get_property_value(element.get(), "Value") == value)
      continue;

    set_setting_element_value(element.get(), bit);

    MonoRoot manager(get_property_object(mono_object_get_class(element.get()),
                                         element.get(), "UIManager"));
    MonoRoot id(get_property_object(mono_object_get_class(element.get()),
                                    element.get(), "Id"));
    void *args[] = {id.get()};

    if (manager.get() && id.get())
      call_method(manager.get(), "ResetMenuItem", 1, args);
  }

  for (unsigned i = 0; i < OVERLAY_DROPDOWN_COUNT; ++i) {
    MonoRoot element(handle_target(overlay_list_elements[i]));

    if (!element.get())
      continue;

    std::string value = std::to_string(overlay_choice_value(OverlayListId(i)));

    if (get_property_value(element.get(), "Value") == value)
      continue;

    set_overlay_list_value(element.get(), OverlayListId(i));

    MonoRoot manager(get_property_object(mono_object_get_class(element.get()),
                                         element.get(), "UIManager"));
    MonoRoot id(get_property_object(mono_object_get_class(element.get()),
                                    element.get(), "Id"));
    void *args[] = {id.get()};

    if (manager.get() && id.get())
      call_method(manager.get(), "ResetMenuItem", 1, args);
  }
}

#endif

#ifdef __PROSPERO__

uint32_t refresh_manager = 0;
static std::string refresh_page;
static bool refresh_popped = false;
static int refresh_delay = 0;

static bool page_resource_for(const std::string &page, const char **file,
                              const char **root) {
  if (page == "payload_list") {
    *file = "payload_list.xml";
    *root = "id_payload_list";
  } else if (page == "manager_payloads") {
    *file = "manager_payloads.xml";
    *root = "id_manager_payloads";
  } else if (page == "auto_payloads") {
    *file = "auto_payloads.xml";
    *root = "id_auto_payloads";
  } else if (page == "plugins") {
    *file = "plugins.xml";
    *root = "id_plugins";
  } else if (page == "pkg") {
    *file = "pkg_installer.xml";
    *root = "id_package_installer";
  } else if (page == "pkg_queue") {
    *file = "pkg_queue.xml";
    *root = "id_pkg_queue";
  } else if (page == "cheats") {
    *file = "cheats.xml";
    *root = "id_cheats";
  } else if (page == "overlay_order") {
    *file = kOverlayOrderFile;
    *root = kOverlayOrderPage;
  } else if (page == kFolderSortKey) {
    static std::string sort_file;

    sort_file = kFolderSortFile + std::to_string(folder_draft().slot) + ".xml";
    *file = sort_file.c_str();
    *root = kFolderSortPage;
  } else if (page.starts_with(kPackageSourceFile)) {
    static std::string source_file;
    static std::string source_root;

    source_file = page + ".xml";
    source_root = kPackagePagePrefix + page.substr(strlen(kPackageSourceFile));
    *file = source_file.c_str();
    *root = source_root.c_str();
  } else if (page.starts_with(kPluginAutoFile)) {
    static std::string rule_file;
    static std::string rule_root;

    rule_file = page + ".xml";
    rule_root = kPluginAutoPage + page.substr(strlen(kPluginAutoFile));
    *file = rule_file.c_str();
    *root = rule_root.c_str();
  } else
    return false;

  return true;
}

void queue_page_refresh(MonoObject *element, const char *page) {
  MonoClass *klass = find_property_class(element, "UIManager");

  if (!klass)
    return;

  MonoObject *manager = Get_Property<MonoObject *>(klass, element, "UIManager");

  if (!manager)
    return;

  if (refresh_manager)
    mono_gchandle_free(refresh_manager);

  refresh_manager = mono_gchandle_new(manager, 1);
  refresh_page = page;
  refresh_popped = false;
  refresh_delay = kRefreshQueueDelay;
}

static void end_page_refresh() {
  if (refresh_manager)
    mono_gchandle_free(refresh_manager);

  refresh_manager = 0;
  refresh_page.clear();
  refresh_popped = false;
  refresh_delay = 0;
}

struct PageRow {
  std::string tag;
  std::string id;
  std::map<std::string, std::string> attrs;
};

static bool parse_page_rows(const std::string &xml, std::vector<PageRow> &rows,
                            std::string *title = nullptr) {
  if (xml.empty())
    return false;

  XMLDocument doc;

  if (doc.Parse(xml.c_str(), xml.size()) != XML_SUCCESS)
    return false;

  XMLElement *root = doc.FirstChildElement("system_settings");

  if (!root)
    return false;

  XMLElement *list = root->FirstChildElement("setting_list");

  if (!list)
    return false;

  if (title)
    if (const char *text = list->Attribute("title"))
      *title = text;

  for (XMLElement *e = list->FirstChildElement(); e;
       e = e->NextSiblingElement()) {
    const char *id = e->Attribute("id");

    if (!id)
      continue;

    PageRow row;

    row.tag = e->Name();
    row.id = id;

    for (const XMLAttribute *a = e->FirstAttribute(); a; a = a->Next())
      row.attrs[a->Name()] = a->Value();

    rows.push_back(row);
  }

  return true;
}

static bool generate_page_xml(const std::string &page, std::string &xml) {
  if (page == "payload_list")
    generate_payloads_xml(xml, false);
  else if (page == "manager_payloads")
    generate_manager_payloads_xml(xml);
  else if (page == "auto_payloads")
    generate_payloads_xml(xml, true);
  else if (page == "plugins")
    generate_plugins_xml(xml);
  else if (page == "pkg")
    generate_pkg_installer_xml(xml);
  else if (page == "pkg_queue")
    generate_pkg_queue_xml(xml);
  else if (page == "cheats")
    generate_cheats_xml(xml, cheats_served_shortcut);
  else if (page == "overlay_order")
    xml = overlay_order_xml();
  else if (page == kFolderSortKey)
    xml = folder_sort_xml();
  else if (page.starts_with(kPackageSourceFile))
    xml = package_source_xml(page.substr(strlen(kPackageSourceFile)));
  else if (page.starts_with(kPluginAutoFile))
    xml = plugin_auto_xml(page.substr(strlen(kPluginAutoFile)));
  else
    return false;

  return !xml.empty();
}

static MonoClass *element_data_class(const std::string &tag) {
  const char *name = nullptr;

  if (tag == "toggle_switch")
    name = "ToggleSwitchElementData";
  else if (tag == "label")
    name = "LabelElementData";
  else if (tag == "link")
    name = "LinkElementData";
  else if (tag == "button")
    name = "ButtonElementData";
  else
    return nullptr;

  return settings_class(name);
}

static void apply_row_attrs(MonoClass *klass, MonoObject *data,
                            const PageRow &row) {
  struct Mapping {
    const char *attr;
    const char *property;
  };

  static const Mapping mappings[] = {{"id", "Id"},
                                     {"title", "Title"},
                                     {"second_title", "SecondTitle"},
                                     {"third_title", "ThirdTitle"},
                                     {"icon", "Icon"},
                                     {"description", "Description"},
                                     {"file", "File"},
                                     {"target_id", "TargetId"},
                                     {"confirm", "Confirm"}};

  for (const Mapping &mapping : mappings) {
    auto found = row.attrs.find(mapping.attr);

    if (found == row.attrs.end())
      continue;

    Set_Property(klass, data, mapping.property,
                 mono_string_new(Root_Domain, found->second.c_str()));
  }
}

static MonoObject *make_element_data(const PageRow &row) {
  MonoClass *klass = element_data_class(row.tag);

  if (!klass)
    return nullptr;

  MonoObject *data = new_object(klass);

  if (!data)
    return nullptr;

  mono_runtime_object_init(data);
  apply_row_attrs(klass, data, row);

  return data;
}

static void update_live_row(MonoObject *manager, const PageRow &row) {
  MonoClass *get = find_method_class(manager, "GetElement", 1);

  if (!get)
    return;

  MonoObject *element =
      Invoke<MonoObject *>(pui_img, get, manager, "GetElement",
                           mono_string_new(Root_Domain, row.id.c_str()));

  if (!element)
    return;

  MonoClass *element_class = find_property_class(element, "Data");

  if (!element_class)
    return;

  MonoObject *data = Get_Property<MonoObject *>(element_class, element, "Data");

  if (!data)
    return;

  apply_row_attrs(mono_object_get_class(data), data, row);

  if (MonoClass *reset = find_method_class(manager, "ResetMenuItem", 1))
    Invoke<void>(pui_img, reset, manager, "ResetMenuItem",
                 mono_string_new(Root_Domain, row.id.c_str()));
}

static const PageRow *find_row(const std::vector<PageRow> &rows,
                               const PageRow &want) {
  for (const PageRow &row : rows)
    if (row.id == want.id && row.tag == want.tag)
      return &row;

  return nullptr;
}

static void retitle_page(MonoObject *manager, const std::string &title) {
  MonoClass *manager_class = find_property_class(manager, "CurrentScene");

  if (title.empty() || !manager_class)
    return;

  MonoObject *page =
      Get_Property<MonoObject *>(manager_class, manager, "CurrentScene");

  MonoClass *klass = find_property_class(page, "Title");

  if (!klass)
    return;

  Set_Property(klass, page, "Title",
               mono_string_new(Root_Domain, title.c_str()));

  if (MonoClass *reset = find_method_class(page, "ResetHeader", 0))
    Invoke<void>(pui_img, reset, page, "ResetHeader");
}

static bool refresh_rows_in_place(MonoObject *manager,
                                  const std::string &page) {
  std::vector<PageRow> old_rows;
  std::vector<PageRow> new_rows;
  std::string fresh;
  std::string old_title;
  std::string new_title;

  auto served = served_page_xml.find(page);

  if (served == served_page_xml.end() ||
      !parse_page_rows(served->second, old_rows, &old_title))
    return false;

  if (!generate_page_xml(page, fresh) ||
      !parse_page_rows(fresh, new_rows, &new_title))
    return false;

  if (new_title != old_title)
    retitle_page(manager, new_title);

  MonoClass *remove = find_method_class(manager, "RemoveMenuItem", 1);
  MonoClass *add = find_method_class(manager, "AddMenuItem", 2);

  if (!remove || !add)
    return false;

  for (const PageRow &row : old_rows)
    if (!find_row(new_rows, row))
      Invoke<void>(pui_img, remove, manager, "RemoveMenuItem",
                   mono_string_new(Root_Domain, row.id.c_str()));

  std::string previous;
  std::string first_kept;

  for (const PageRow &row : new_rows)
    if (find_row(old_rows, row)) {
      first_kept = row.id;
      break;
    }

  MonoClass *insert = find_method_class(manager, "InsertMenuItem", 2);

  for (const PageRow &row : new_rows) {
    const PageRow *before = find_row(old_rows, row);

    if (before) {
      if (before->attrs != row.attrs)
        update_live_row(manager, row);
    } else if (MonoObject *data = make_element_data(row)) {
      if (previous.empty() && !first_kept.empty() && insert)
        Invoke<void>(pui_img, insert, manager, "InsertMenuItem", data,
                     mono_string_new(Root_Domain, first_kept.c_str()));
      else
        Invoke<void>(pui_img, add, manager, "AddMenuItem", data,
                     mono_string_new(Root_Domain, previous.c_str()));
    }

    previous = row.id;
  }

  served_page_xml[page] = fresh;

  const std::vector<payload_entry> payload_flags = payload_entries();

  for (const xml_file_ident &entry : xml_files) {
    if (!set_value_method || entry.plugin)
      continue;

    MonoClass *get = find_method_class(manager, "GetElement", 1);

    if (!get)
      break;

    MonoObject *element =
        Invoke<MonoObject *>(pui_img, get, manager, "GetElement",
                             mono_string_new(Root_Domain, entry.ident.c_str()));

    if (!element)
      continue;

    bool on =
        entry.auto_load
            ? entry_auto(payload_flags, entry.file)
            : path_exists(
                  (std::string(PAYLOAD_TMP) + entry.file + ".pid").c_str());
    MonoString *value = mono_string_new(Root_Domain, on ? "1" : "0");

    mono_runtime_invoke(set_value_method, element, (void **)&value, nullptr);
  }

  if (!pending_focus.empty()) {
    if (MonoClass *focus = find_method_class(manager, "FocusTo", 1))
      Invoke<void>(pui_img, focus, manager, "FocusTo",
                   mono_string_new(Root_Domain, pending_focus.c_str()));

    pending_focus.clear();
  }

  return true;
}

void sync_debug_row() {
  static constexpr const char *kRow = "id_nexhen_debug_settings";
  static unsigned ticks = 0;

  if (debug_row_checks <= 0 || ticks++ % 15)
    return;

  debug_row_checks--;

  if (!toolbox_root_row(focused_item_id()))
    return;

  MonoClass *klass = settings_class("UIManager");
  MonoObject *manager =
      klass ? Get_Property<MonoObject *>(klass, nullptr, "Instance") : nullptr;
  MonoClass *get = manager ? find_method_class(manager, "GetElement", 1) : 0;
  MonoClass *remove =
      manager ? find_method_class(manager, "RemoveMenuItem", 1) : 0;
  MonoClass *add = manager ? find_method_class(manager, "AddMenuItem", 2) : 0;

  if (!get || !remove || !add)
    return;

  debug_row_checks = 0;

  bool shown =
      Invoke<MonoObject *>(pui_img, get, manager, "GetElement",
                           mono_string_new(Root_Domain, kRow)) != nullptr;
  bool wanted =
      number_setting(SHELLUI_NUMBER_DEBUG_MENU) != SHELLUI_DEBUG_MENU_OFF;

  if (shown == wanted)
    return;

  if (!wanted) {
    Invoke<void>(pui_img, remove, manager, "RemoveMenuItem",
                 mono_string_new(Root_Domain, kRow));
    return;
  }

  std::string xml;
  std::vector<PageRow> rows;

  generate_toolbox_xml(xml);

  if (!parse_page_rows(xml, rows)) {
    hen_log(WARN, "[Settings] The toolbox page did not parse, the Debug "
                  "Settings row was not added");
    return;
  }

  std::string previous;

  for (const PageRow &row : rows) {
    if (row.id != kRow) {
      previous = row.id;
      continue;
    }

    MonoObject *data = make_element_data(row);

    if (data && !previous.empty()) {
      Invoke<void>(pui_img, add, manager, "AddMenuItem", data,
                   mono_string_new(Root_Domain, previous.c_str()));
    }

    return;
  }
}

void run_pending_page_refresh() {
  if (!refresh_manager)
    return;

  if (refresh_delay > 0) {
    refresh_delay--;
    return;
  }

  MonoObject *manager = mono_gchandle_get_target(refresh_manager);

  const char *file = nullptr;
  const char *root = nullptr;

  if (!manager || !page_resource_for(refresh_page, &file, &root)) {
    hen_log(WARN, "[Refresh] Dropped the refresh of %s: %s",
            refresh_page.c_str(),
            manager ? "no resource for that page" : "the UI manager is gone");
    end_page_refresh();
    return;
  }

  if (refresh_rows_in_place(manager, refresh_page)) {
    if (refresh_page == "cheats")
      if (MonoObject *page = current_setting_page()) {
        drop_hint_strip();
        spawn_hint_strip(page);
      }

    end_page_refresh();
    return;
  }

  hen_log(WARN, "[Refresh] Could not rebuild %s in place, re-pushing", file);

  if (!refresh_popped) {
    if (MonoClass *pop = find_method_class(manager, "Pop", 1))
      Invoke<void>(pui_img, pop, manager, "Pop", (int)kTransitionFade);

    refresh_popped = true;
    refresh_delay = kRefreshPushDelay;

    return;
  }

  MonoClass *push = find_method_class(manager, "Push", 3);

  if (!push) {
    hen_log(FAIL, "[Refresh] No Push(resource, root, anim) on the UI manager");
    end_page_refresh();
    return;
  }

  Invoke<void>(pui_img, push, manager, "Push",
               mono_string_new(Root_Domain, file),
               mono_string_new(Root_Domain, root), (int)kTransitionFade);

  end_page_refresh();
}

#endif
