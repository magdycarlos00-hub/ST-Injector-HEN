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

unsigned resource_hook, start_settings_hook;
unsigned topmenu_string_hook, topmenu_image_hook;

MonoObject *resource_stream_detour(MonoObject *instance, MonoString *name) {
  MonoHookScope active;
  auto stock =
      original<MonoObject *(*)(MonoObject *, MonoString *)>(resource_hook);

  if (stopping())
    return stock(instance, name);

  const std::string resource = Mono_to_String(name);

  if (resource == "Sce.Vsh.ShellUI.src.Sce.Vsh.ShellUI.Settings."
                  "Plugins.nexhen_toolbox.xml") {
    if (auto *stream = new_mono_xml_from_string(build_toolbox_xml())) {
      return stream;
    }
  }

  if (const std::string key = package_source_key(resource); !key.empty()) {
    const std::string xml = package_source_xml(key);

    if (auto *stream = xml.empty() ? nullptr : new_mono_xml_from_string(xml)) {
      return stream;
    }
  }

  if (is_overlay_order_resource(resource)) {
    const std::string xml = overlay_order_xml();

    if (auto *stream = xml.empty() ? nullptr : new_mono_xml_from_string(xml)) {
      return stream;
    }
  }

  if (const std::string key = plugin_auto_key(resource); !key.empty()) {
    const std::string xml = plugin_auto_xml(key);

    if (auto *stream = xml.empty() ? nullptr : new_mono_xml_from_string(xml)) {
      return stream;
    }
  }

  static constexpr char root_page[] = ".SettingsRoot.data.settings_root.xml";

  if (resource.size() > sizeof(root_page) - 1 &&
      !resource.compare(resource.size() - (sizeof(root_page) - 1),
                        std::string::npos, root_page)) {
    const std::string xml =
        settings_root_xml(stream_to_string(stock(instance, name)));
    MonoObject *stream = xml.empty() ? nullptr : new_mono_xml_from_string(xml);

    if (!stream)
      hen_log(WARN, "[Settings] Root page left as the firmware has it");

    if (stream)
      return stream;
  }

  return stock(instance, name);
}

void ps_plus_launch_detour(MonoObject *) {
  MonoHookScope active;

  if (stopping())
    return;

  MonoRoot uri((MonoObject *)mono_string_new(
      Root_Domain, "pssettings:play?mode=settings&function=nexhen_toolbox"));

  bool ok =
      uri.get() && boot_and_add((MonoString *)uri.get(), nullptr, nullptr);

  if (!ok)
    hen_log(FAIL, "[Toolbox] Settings launch failed");
}

MonoString *ps_plus_launch_url_detour(MonoObject *) {
  MonoHookScope active;

  return mono_string_new(
      Root_Domain, "pssettings:play?mode=settings&function=nexhen_toolbox");
}

void start_settings_detour(MonoObject *instance) {
  MonoHookScope active;

  if (!stopping()) {
    MonoRoot key((MonoObject *)mono_string_new(Root_Domain, "function"));
    void *key_args[] = {key.get()};
    auto *function =
        (MonoString *)call_method(instance, "get_Item", 1, key_args);

    if (Mono_to_String(function) == "nexhen_toolbox") {
      MonoRoot section_key(
          (MonoObject *)mono_string_new(Root_Domain, "section"));
      void *section_args[] = {section_key.get()};
      MonoRoot section(call_method(instance, "get_Item", 1, section_args));
      const char *page =
          toolbox_page(Mono_to_String((MonoString *)section.get()));
      MonoRoot manager(
          app_singleton("Sce.Vsh.ShellUI.Settings.Core", "UIManager"));

      auto *ui = manager.get() ? manager.get()
                               : get_field_value(instance, "uiManager");
      MonoRoot ui_root(ui);
      MonoRoot file(
          (MonoObject *)mono_string_new(Root_Domain, "nexhen_toolbox.xml"));
      MonoRoot root((MonoObject *)mono_string_new(Root_Domain, page));
      int transition = 0, ok = 0;
      void *args[] = {file.get(), root.get(), &transition};

      if (ui_root.get())
        invoke_managed(
            find_method(mono_object_get_class(ui_root.get()), "Push", 3),
            ui_root.get(), args, &ok);

      if (!ok)
        hen_log(WARN, "[Toolbox] UIManager.Push unavailable");

      return;
    }
  }

  original<void (*)(MonoObject *)>(start_settings_hook)(instance);
}

unsigned ps_plus_text_hook;
static uint32_t ps_plus_panel;
static constexpr const char *ps_plus_caption =
    "ST Injector · Payloads, plugins, cheats, packages & settings";

static void
collect_labels(MonoObject *widget,
               std::vector<std::pair<MonoObject *, std::string>> &out,
               int depth) {
  for (MonoObject *child =
           widget && depth < 8
               ? call_method(widget, "get_FirstChildBase", 0, nullptr)
               : nullptr;
       child; child = call_method(child, "get_NextSiblingBase", 0, nullptr)) {
    std::string text = get_property_value(child, "Text");

    if (!text.empty())
      out.emplace_back(child, text);

    collect_labels(child, out, depth + 1);
  }
}

MonoObject *ps_plus_panel_detour(MonoObject *plugin) {
  MonoHookScope active;
  MonoObject *widget =
      original<MonoObject *(*)(MonoObject *)>(ps_plus_text_hook)(plugin);

  if (ps_plus_panel)
    mono_gchandle_free(ps_plus_panel);

  ps_plus_panel = widget ? mono_gchandle_new_weakref(widget, false) : 0;
  return widget;
}

void refresh_ps_plus_caption() {
  MonoObject *widget =
      ps_plus_panel ? mono_gchandle_get_target(ps_plus_panel) : nullptr;

  if (!widget)
    return;

  MonoRoot root(widget);
  std::vector<std::pair<MonoObject *, std::string>> labels;

  collect_labels(widget, labels, 0);

  for (auto &label : labels) {
    if (label.second == ps_plus_caption || label.second == TOOLBOX_TITLE ||
        label.second.find(" Toolbox") != std::string::npos)
      continue;

    static bool logged;

    if (!logged) {
      logged = true;
      hen_log(INFO, "[Toolbox] Replaced PS Plus panel text: %s",
              label.second.c_str());
    }

    set_property_value(label.first, "Text",
                       mono_string_new(Root_Domain, ps_plus_caption));
  }
}

MonoString *top_menu_string_detour(MonoString *name, MonoObject *list) {
  MonoHookScope active;

  const std::string key = stopping() ? std::string() : Mono_to_String(name);

  if (key == "msg_psplus_long")
    return mono_string_new(Root_Domain, TOOLBOX_TITLE);

  return original<MonoString *(*)(MonoString *, MonoObject *)>(
      topmenu_string_hook)(name, list);
}

void top_menu_image_detour(void *a, void *b, MonoString *uri, void *d, void *e,
                           void *f) {
  MonoHookScope active;
  MonoRoot replacement(
      !stopping() && Mono_to_String(uri) == "cxml://TopMenuPlugin/tex_plus"
          ? (MonoObject *)mono_string_new(Root_Domain, LOGO_URI)
          : nullptr);

  original<void (*)(void *, void *, MonoString *, void *, void *, void *)>(
      topmenu_image_hook)(
      a, b, replacement.get() ? (MonoString *)replacement.get() : uri, d, e, f);
}

#endif

#ifdef __PROSPERO__

static bool is_debug_settings = false;
static bool is_pkg_installer = false;
static bool is_pkg_queue = false;
static bool is_payloads_settings = false;
static bool is_payload_list_settings = false;
static bool is_manager_payloads_settings = false;
static bool is_auto_payloads_settings = false;
static bool is_plugins_settings = false;
static bool is_cheats_settings = false;
static bool is_config_settings = false;
static bool is_overlay_order = false;
static bool is_folder_sort = false;
static bool cheats_shortcut = false;
static bool stock_debug_open = false;
static bool stock_debug_mini = false;
int debug_row_checks = 0;
static std::string pkg_source_page;
static std::string plugin_auto_page;
static std::string toolbox_page;

const char *toolbox_refresh_key() {
  if (toolbox_page == "plugins")
    return "plugins";

  if (toolbox_page == "pkg")
    return "pkg";

  if (toolbox_page == "cheats")
    return "cheats";

  if (toolbox_page == kFolderEditPage)
    return kFolderSortKey;

  return nullptr;
}

std::string open_page;
bool cheats_served_shortcut = false;
std::map<std::string, std::string> served_page_xml;
std::string pending_focus;
MonoMethod *set_value_method = nullptr;

MonoClass *settings_class(const char *name) {
  static MonoImage *leg_img = nullptr;

  if (!leg_img) {
    MonoAssembly *assembly = mono_domain_assembly_open(Root_Domain, legacy_dec);

    if (!assembly)
      return nullptr;

    leg_img = mono_assembly_get_image(assembly);
  }

  if (!leg_img)
    return nullptr;

  return mono_class_from_name(leg_img, UI3_dec, name);
}

bool our_settings_page() {
  return is_debug_settings || is_pkg_installer || is_pkg_queue ||
         is_payloads_settings || is_payload_list_settings ||
         is_manager_payloads_settings || is_auto_payloads_settings ||
         is_plugins_settings || is_cheats_settings || is_config_settings ||
         is_overlay_order || is_folder_sort || !pkg_source_page.empty() ||
         !plugin_auto_page.empty();
}

static bool resource_is(const std::string &name, const char *full) {
  if (name == full)
    return true;

  std::string_view want(full);
  size_t dot = want.rfind('.');

  if (dot == std::string_view::npos || !dot)
    return false;

  size_t at = want.rfind('.', dot - 1);

  if (at == std::string_view::npos)
    return false;

  return name.ends_with(want.substr(at));
}

static int folder_sort_slot(const std::string &resource) {
  const std::string mark = std::string(".") + kFolderSortFile;
  size_t at = resource.rfind(mark);

  if (at == std::string::npos || !resource.ends_with(".xml"))
    return -1;

  std::string digits = resource.substr(at + mark.size());

  digits.resize(digits.size() - 4);

  if (digits.empty() || !std::all_of(digits.begin(), digits.end(), ::isdigit))
    return -1;

  return std::atoi(digits.c_str());
}

uint64_t manifest_stream_detour(uint64_t Instance, MonoString *FileName) {
  std::string new_xml_string;
  std::string resourceName = Mono_to_String(FileName);

  bool is_toolbox_entry = resource_is(resourceName, toolbox_entry_xml);

  is_debug_settings =
      resource_is(resourceName, debug_settings_xml) || is_toolbox_entry;
  is_pkg_installer = resource_is(resourceName, pkg_installer_xml);
  is_pkg_queue = resource_is(resourceName, pkg_queue_xml);
  is_payloads_settings = resource_is(resourceName, payloads_settings_xml);
  is_payload_list_settings =
      resource_is(resourceName, payload_list_settings_xml);
  is_manager_payloads_settings =
      resource_is(resourceName, manager_payloads_settings_xml);
  is_auto_payloads_settings =
      resource_is(resourceName, auto_payloads_settings_xml);
  is_plugins_settings = resource_is(resourceName, plugins_settings_xml);
  is_cheats_settings = resource_is(resourceName, cheats_settings_xml);
  is_config_settings = resource_is(resourceName, config_settings_xml);
  is_overlay_order = is_overlay_order_resource(resourceName);

  int folder_slot = folder_sort_slot(resourceName);

  is_folder_sort = folder_slot >= 0;
  pkg_source_page = package_source_key(resourceName);
  plugin_auto_page = plugin_auto_key(resourceName);

  if (is_payload_list_settings)
    open_page = "payload_list";
  else if (is_manager_payloads_settings)
    open_page = "manager_payloads";
  else if (is_auto_payloads_settings)
    open_page = "auto_payloads";
  else if (is_plugins_settings)
    open_page = "plugins";
  else if (is_pkg_installer)
    open_page = "pkg";
  else if (is_pkg_queue)
    open_page = "pkg_queue";
  else if (is_cheats_settings)
    open_page = "cheats";
  else if (is_overlay_order)
    open_page = "overlay_order";
  else if (is_folder_sort)
    open_page = kFolderSortKey;
  else if (!pkg_source_page.empty())
    open_page = kPackageSourceFile + pkg_source_page;
  else if (!plugin_auto_page.empty())
    open_page = kPluginAutoFile + plugin_auto_page;
  else {
    const char *key = is_debug_settings ? toolbox_refresh_key() : nullptr;

    if (key)
      open_page = key;
    else
      open_page.clear();
  }

  rescan_storage_for(open_page);

  if (cheats_shortcut && is_debug_settings && !is_toolbox_entry) {
    is_debug_settings = false;
    is_cheats_settings = true;
    open_page = "cheats";
  }

  if (is_cheats_settings)
    cheats_served_shortcut = cheats_shortcut;
  else if (is_debug_settings && !is_toolbox_entry && toolbox_page == "cheats")
    cheats_served_shortcut = true;

  if (!our_settings_page()) {
    static constexpr std::string_view alias = ".stock_debug_settings";
    size_t at = resourceName.rfind(alias);

    if (at == std::string::npos)
      return GetManifestResourceStream_orig(Instance, FileName);

    stock_debug_open = true;
    stock_debug_mini =
        number_setting(SHELLUI_NUMBER_DEBUG_MENU) == SHELLUI_DEBUG_MENU_MINI;

    std::string rest = resourceName.substr(at + alias.size());
    std::string real = resourceName.substr(0, at + 1) +
                       "DebugSettings.data.debug_settings" + rest;
    MonoString *name = mono_string_new(Root_Domain, real.c_str());

    if (rest != ".xml")
      return GetManifestResourceStream_orig(Instance, name);

    if (stock_debug_mini)
      return GetManifestResourceStream_orig(
          Instance,
          mono_string_new(Root_Domain,
                          (resourceName.substr(0, at + 1) +
                           "DebugSettings.data.debug_settings_game.xml")
                              .c_str()));

    std::string xml = stock_debug_xml(stream_to_string(
        (MonoObject *)GetManifestResourceStream_orig(Instance, name)));
    MonoObject *stream = xml.empty() ? nullptr : new_mono_xml_from_string(xml);

    return stream ? (uint64_t)stream
                  : GetManifestResourceStream_orig(Instance, name);
  }

  stock_debug_open = false;

  if (!MemoryStream_IO) {
    MonoImage *mscorelib_image = mono_get_corlib();

    if (!mscorelib_image)
      return GetManifestResourceStream_orig(Instance, FileName);

    MemoryStream_IO =
        mono_class_from_name(mscorelib_image, "System.IO", "MemoryStream");

    if (!MemoryStream_IO)
      return GetManifestResourceStream_orig(Instance, FileName);
  }

  if (is_debug_settings) {
    if (is_toolbox_entry)
      new_xml_string = build_toolbox_xml_for_root(toolbox_entry_id);
    else if (!toolbox_page.empty())
      new_xml_string = build_toolbox_page_xml(toolbox_page);

    if (new_xml_string.empty())
      generate_toolbox_xml(new_xml_string);
  } else if (is_pkg_installer) {
    generate_pkg_installer_xml(new_xml_string);
  } else if (is_pkg_queue) {
    generate_pkg_queue_xml(new_xml_string);
  } else if (is_payloads_settings)
    generate_payloads_menu_xml(new_xml_string);
  else if (is_payload_list_settings)
    generate_payloads_xml(new_xml_string, false);
  else if (is_manager_payloads_settings)
    generate_manager_payloads_xml(new_xml_string);
  else if (is_auto_payloads_settings)
    generate_payloads_xml(new_xml_string, true);
  else if (is_plugins_settings)
    generate_plugins_xml(new_xml_string);
  else if (is_cheats_settings) {
    generate_cheats_xml(new_xml_string, cheats_shortcut);
  } else if (is_config_settings)
    generate_config_xml(new_xml_string);
  else if (is_overlay_order)
    new_xml_string = overlay_order_xml();
  else if (is_folder_sort) {
    folder_draft_begin(folder_slot);
    new_xml_string = folder_sort_xml();
  } else if (!pkg_source_page.empty())
    new_xml_string = package_source_xml(pkg_source_page);
  else if (!plugin_auto_page.empty())
    new_xml_string = plugin_auto_xml(plugin_auto_page);

  cheats_shortcut = false;

  if (!open_page.empty())
    served_page_xml[open_page] = new_xml_string;

  MonoObject *stream = new_mono_xml_from_string(new_xml_string);

  return stream ? (uint64_t)stream
                : GetManifestResourceStream_orig(Instance, FileName);
}

int sbl_debug_menu_detour() {
  if (stock_debug_open && stock_debug_mini)
    return 0;

  return SblAllowDebugMenu_orig();
}

int sbl_minimum_debug_menu_detour() {
  if (stock_debug_open && stock_debug_mini)
    return 1;

  return SblAllowMinimumDebugMenu_orig();
}

static bool replace_debug_settings_label(std::string &json) {
  const std::string key = "\"label\":\"";
  bool changed = false;

  for (size_t at = json.find(key); at != std::string::npos;
       at = json.find(key, at + 1)) {
    size_t from = at + key.size();
    size_t to = json.find('"', from);

    if (to == std::string::npos)
      break;

    std::string label = json.substr(from, to - from);

    if (label.find(debug_settings_stock_label) == std::string::npos)
      continue;

    json.replace(from, to - from, toolbox_entry_label);
    changed = true;
    break;
  }

  return changed;
}

static std::string inject_toolbox_entry(const std::string &json) {
  const std::string stock_entry =
      std::string("\"itemId\":\"") + toolbox_entry_id +
      "\",\"itemProps\":{\"label\":\"" + toolbox_entry_stock_label + "\"}";
  const std::string toolbox_entry =
      std::string("\"itemId\":\"") + toolbox_entry_id +
      "\",\"itemProps\":{\"label\":\"" + toolbox_entry_label + "\"}";

  std::string out = json;
  size_t pos = out.find(stock_entry);

  if (pos != std::string::npos)
    out.replace(pos, stock_entry.size(), toolbox_entry);

  replace_debug_settings_label(out);

  return out;
}

static MonoString *inject_toolbox_entry(MonoString *result) {
  if (!result)
    return result;

  std::string json = Mono_to_String(result);

  if (json.find("\"itemProps\"") == std::string::npos)
    return result;

  if (stock_debug_open ||
      json.find("id_nexhen_debug_settings") != std::string::npos)
    return result;

  std::string injected = inject_toolbox_entry(json);

  if (injected == json)
    return result;

  return mono_string_new(Root_Domain, injected.c_str());
}

MonoString *jtoken_to_string_detour(MonoObject *Instance) {
  if (!JToken_ToString_orig)
    return nullptr;

  return inject_toolbox_entry(JToken_ToString_orig(Instance));
}

MonoString *json_serialize_detour(MonoObject *value) {
  if (!JsonConvert_SerializeObject_orig)
    return nullptr;

  return inject_toolbox_entry(JsonConvert_SerializeObject_orig(value));
}

static bool handle_uri_boot_common(MonoString *uri) {
  if (!uri)
    return false;

  std::string uri_str = Mono_to_String(uri);

  toolbox_page.clear();

  if (uri_str.find(NAME "?Cheats") != std::string::npos) {
    return cheats_shortcut = true;
  }

  if (is_homeui_nav_uri(uri_str)) {
    cheats_shortcut = false;
    toolbox_page = homeui_nav_page(uri_str);

    return true;
  }

  return false;
}

const char *debug_settings_boot_uri() {
  if (post_11xx)
    return "pssettings:play?function=debug_settings_old";

  return "pssettings:play?mode=settings&function=debug_settings";
}

bool settings_page_open() {
  MonoClass *klass = settings_class("UIManager");
  MonoObject *manager =
      klass ? Get_Property<MonoObject *>(klass, nullptr, "Instance") : nullptr;

  if (!manager)
    return false;

  return get_property_object(klass, manager, "CurrentScene") != nullptr;
}

bool close_settings_page() {
  MonoClass *klass = settings_class("UIManager");
  MonoObject *manager =
      klass ? Get_Property<MonoObject *>(klass, nullptr, "Instance") : nullptr;
  MonoMethod *pop = klass ? find_method(klass, "Pop", 1) : nullptr;
  int animation = 0, ok = 0;
  void *args[] = {&animation};

  if (manager && pop)
    invoke_managed(pop, manager, args, &ok);

  return ok;
}

static void open_folder_page(const char *page) {
  if (!boot_available())
    return;

  toolbox_page = page;
  cheats_shortcut = false;

  const char *redirect = debug_settings_boot_uri();
  MonoRoot uri(
      reinterpret_cast<MonoObject *>(mono_string_new(Root_Domain, redirect)));
  MonoRoot none(
      reinterpret_cast<MonoObject *>(mono_string_new(Root_Domain, "")));

  if (uri.get() && none.get())
    boot_uri(reinterpret_cast<MonoString *>(uri.get()), 0,
             reinterpret_cast<MonoString *>(none.get()));
}

static bool route_boot(MonoString *uri, int opt,
                       MonoString *titleIdForBootAction) {
  if (uri && Mono_to_String(uri).find("nexhenClose=1") != std::string::npos) {
    if (!ipc_send(EXIT_APP, {}))
      notify("There is no running app to close");

    return true;
  }

  switch (uri ? handle_folder_uri(Mono_to_String(uri)) : FolderUri::NotOurs) {
  case FolderUri::Done:
    return true;
  case FolderUri::OpenRename:
    return true;
  case FolderUri::OpenPick:
    open_folder_page(kFolderPickPage);
    return true;
  case FolderUri::OpenEdit:
    open_folder_page(kFolderEditPage);
    return true;
  case FolderUri::NotOurs:
    break;
  }

  if (handle_uri_boot_common(uri)) {
    const char *redirect = debug_settings_boot_uri();

    return boot_uri(mono_string_new(Root_Domain, redirect), opt,
                    titleIdForBootAction);
  }

  return boot_uri(uri, opt, titleIdForBootAction);
}

bool boot_helper_detour(MonoString *uri, int opt,
                        MonoString *titleIdForBootAction) {
  return route_boot(uri, opt, titleIdForBootAction);
}

bool boot_helper_old_detour(MonoString *uri, int opt) {
  return route_boot(uri, opt, nullptr);
}

void rescan_storage_for(const std::string &page) {
  if (page == "pkg" || page.starts_with(kPackageSourceFile) ||
      page == "payload_list" || page == "manager_payloads" ||
      page == "auto_payloads" || page == "plugins" ||
      page.starts_with(kPluginAutoFile))
    ipc_send(LIST, {(int32_t)LIST_PKGS, true});
}

MonoString *cxml_uri_detour(MonoObject *Instance, MonoString *uri) {
  if (!uri)
    return CxmlUri_orig(Instance, uri);

  std::string value = Mono_to_String(uri);

  if (value.rfind("//", 0) != 0)
    return CxmlUri_orig(Instance, uri);

  std::string path;

  for (size_t i = 0; i < value.size(); ++i) {
    path += value[i];

    if (value[i] == '/' && i + 1 < value.size() && value[i + 1] == '/')
      ++i;
  }

  return mono_string_new(Root_Domain, path.c_str());
}

#endif
