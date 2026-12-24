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

#include "ipc.h"
#include "log.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "utilities.h"

#ifdef __ORBIS__

static struct title_label {
  uint32_t owner, start, widget, label, generation;
  char title[32], full[32];
  float full_width;
} titles[64];

static uint32_t title_generation;

static constexpr float title_gap = 10.0f;
static constexpr float title_pad_x = 4.0f;
static constexpr float title_pad_y = 2.0f;
static constexpr int64_t versions_retry_ms = 10000;

static std::mutex versions_lock;
static std::map<std::string, std::string> versions;
static std::atomic<bool> versions_busy{false};
static int64_t versions_asked;

static void *versions_thread(void *) {
  std::string blob;

  if (ipc_send(LIST, {(int32_t)LIST_VERSIONS}, &blob)) {
    nlohmann::json list = nlohmann::json::parse(blob, nullptr, false);

    if (list.is_object()) {
      std::lock_guard<std::mutex> guard(versions_lock);

      versions.clear();

      for (auto &entry : list.items())
        if (entry.value().is_string())
          versions[entry.key()] = entry.value().get<std::string>();
    }
  }

  versions_busy = false;

  return nullptr;
}

static void refresh_versions() {
  const int64_t now = uptime_ms();

  if (versions_asked && now - versions_asked < versions_retry_ms)
    return;

  if (versions_busy.exchange(true))
    return;

  versions_asked = now;

  pthread_t thread;

  if (pthread_create(&thread, nullptr, versions_thread, nullptr))
    versions_busy = false;
  else
    pthread_detach(thread);
}

static std::string title_text(const char *id) {
  std::lock_guard<std::mutex> guard(versions_lock);
  auto found = versions.find(id);

  if (found == versions.end()) {
    refresh_versions();
    return id;
  }

  return std::string(id) + "  v" + found->second;
}

static int title_font_size() {
  static int size;

  if (!size) {
    OrbisKernelSwVersion sw{};

    size = !sceKernelGetSystemSwVersion(&sw) && sw.version &&
                   sw.version < 0x07000000
               ? 13
               : 19;
  }

  return size;
}

static float widget_float(MonoObject *widget, const char *name) {
  return Get_Property<float>(mono_object_get_class(widget), widget, name);
}

static void hide_other_title(MonoObject *owner) {
  static bool logged;
  MonoClass *widget = pui_class(pui_ui2, "Widget");
  MonoObject *other =
      widget
          ? Invoke<MonoObject *>(pui_img, widget, owner, "FindWidgetByName",
                                 mono_string_new(Root_Domain, "TitleIdLabel"))
          : nullptr;

  if (!other)
    return;

  Set_Property(mono_object_get_class(other), other, "Visible", false);

  if (!logged) {
    logged = true;
    hen_log(INFO, "[TitleIDs] Hiding the title label another HEN added");
  }
}

static void place_title(MonoObject *owner, MonoObject *start, MonoObject *panel,
                        MonoObject *label) {
  hide_other_title(owner);

  const float width = widget_float(owner, "Width");
  const float text_w = widget_float(label, "Width");
  const float text_h = widget_float(label, "Height");
  const float panel_w = text_w + title_pad_x * 2.0f;
  float bottom = widget_float(owner, "Height");

  if (start && widget_float(start, "Height") > bottom)
    bottom = widget_float(start, "Height");

  MonoClass *klass = mono_object_get_class(panel);

  Set_Property(mono_object_get_class(label), label, "X", title_pad_x);
  Set_Property(mono_object_get_class(label), label, "Y", title_pad_y);
  Set_Property(klass, panel, "Width", panel_w);
  Set_Property(klass, panel, "Height", text_h + title_pad_y * 2.0f);
  Set_Property(klass, panel, "X", (width - panel_w) / 2.0f);
  Set_Property(klass, panel, "Y", bottom + title_gap);
}

static void title_remove(struct title_label *entry) {
  remove_widget(&entry->widget);
  release_handle(&entry->label);
  release_handle(&entry->start);
  release_handle(&entry->owner);
  entry->title[0] = 0;
  entry->full[0] = 0;
  entry->full_width = 0.0f;
}

static void title_for_item(MonoObject *item) {
  MonoObject *visual = item ? get_property_object(mono_object_get_class(item),
                                                  item, "ListVisualizer")
                            : 0;
  MonoObject *decorator = get_field_value(visual, "m_decorator");
  MonoObject *owner = get_field_value(decorator, "m_iconImageBox");
  MonoObject *param = get_field_value(decorator, "m_decoratorParam");
  MonoObject *browse = get_field_value(param, "AppBrowseItem");

  if (!owner || !browse)
    return;

  MonoObject *id =
      get_property_object(mono_object_get_class(browse), browse, "TitleId");

  if (!id)
    return;

  char *raw = mono_string_to_utf8((MonoString *)id);

  if (!raw || !*raw) {
    if (raw)
      mono_free(raw);

    return;
  }

  const std::string full = title_text(raw);
  const std::string id_only = raw;

  mono_free(raw);

  struct title_label *slot = 0;

  for (unsigned i = 0; i < sizeof(titles) / sizeof(*titles); ++i) {
    if (titles[i].owner && handle_target(titles[i].owner) == owner) {
      slot = &titles[i];
      break;
    }

    if (!titles[i].owner && !slot)
      slot = &titles[i];
  }

  if (slot) {
    if (strcmp(slot->full, full.c_str())) {
      snprintf(slot->full, sizeof(slot->full), "%s", full.c_str());
      slot->full_width = 0.0f;
    }

    const bool narrow =
        slot->full_width > 0.0f &&
        slot->full_width + title_pad_x * 2.0f > widget_float(owner, "Width");
    const std::string &label = narrow ? id_only : full;
    const char *text = label.c_str();

    if (slot->owner && !strcmp(slot->title, full.c_str()))
      slot->full_width = widget_float(handle_target(slot->label), "Width");

    if (!slot->owner) {
      slot->owner = mono_gchandle_new(owner, 0);

      if (MonoObject *start = get_field_value(decorator, "m_startArea"))
        slot->start = mono_gchandle_new(start, 0);

      MonoObject *panel =
          create_panel("nexHEN.TitleIdBack", 0.0f, 0.0f, 0.0f, 0.0f,
                       16.0f / 255.0f, 16.0f / 255.0f, 16.0f / 255.0f, 0.8f);
      MonoObject *widget = create_info_label("nexHEN.TitleId", text, 0.0f, 0.0f,
                                             title_font_size());

      if (panel)
        slot->widget = mono_gchandle_new(panel, 0);

      if (widget)
        slot->label = mono_gchandle_new(widget, 0);

      if (!panel || !widget ||
          !widget_append_child(handle_target(slot->widget),
                               handle_target(slot->label)) ||
          !widget_append_child(handle_target(slot->owner),
                               handle_target(slot->widget)))
        title_remove(slot);
    } else if (!(strcmp(slot->title, text) == 0)) {
      set_property_value(handle_target(slot->label), "Text",
                         mono_string_new(Root_Domain, text));
    }

    if (slot->owner) {
      place_title(owner, handle_target(slot->start),
                  handle_target(slot->widget), handle_target(slot->label));
      snprintf(slot->title, sizeof(slot->title), "%s", text);
      slot->generation = title_generation;
    }
  }
}

void update_title_ids() {
  ++title_generation;

  {
    std::lock_guard<std::mutex> guard(versions_lock);

    if (versions.empty())
      refresh_versions();
  }

  MonoObject *manager =
      app_singleton("Sce.Vsh.ShellUI.TopMenu", "ContentsAreaManager");
  MonoObject *scene = get_field_value(manager, "m_scene");
  MonoArray *grids = (MonoArray *)get_field_value(scene, "m_contentsGridList");
  uintptr_t count = grids ? mono_array_length(grids) : 0;

  if (count > 8)
    count = 0;

  for (uintptr_t i = 0; i < count; ++i) {
    MonoObject *grid =
        *(MonoObject **)mono_array_addr_with_size(grids, sizeof(void *), i);
    MonoObject *items = grid ? get_property_object(mono_object_get_class(grid),
                                                   grid, "ActiveItems")
                             : 0;
    MonoObject *boxed =
        items
            ? get_property_object(mono_object_get_class(items), items, "Count")
            : 0;
    int n = boxed ? *(int *)mono_object_unbox(boxed) : 0;

    if (n < 0 || n > 128)
      continue;

    for (int j = 0; j < n; ++j) {
      void *args[] = {&j};

      title_for_item(call_method(items, "get_Item", 1, args));
    }
  }

  for (unsigned i = 0; i < sizeof(titles) / sizeof(*titles); ++i)
    if (titles[i].owner && titles[i].generation != title_generation)
      title_remove(&titles[i]);
}

static bool attached(MonoObject *widget) {
  return widget &&
         get_property_object(mono_object_get_class(widget), widget, "Parent");
}

void place_title_ids() {
  for (unsigned i = 0; i < sizeof(titles) / sizeof(*titles); ++i) {
    struct title_label *entry = &titles[i];

    if (!entry->owner || !entry->widget || !entry->label ||
        entry->generation != title_generation)
      continue;

    MonoObject *owner = handle_target(entry->owner);
    MonoObject *start = handle_target(entry->start);

    if (!attached(owner) || (start && !attached(start)))
      continue;

    place_title(owner, start, handle_target(entry->widget),
                handle_target(entry->label));
  }
}

void remove_title_ids() {
  for (unsigned i = 0; i < sizeof(titles) / sizeof(*titles); ++i)
    title_remove(&titles[i]);
}

#endif
