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

unsigned settings_press_hook, settings_create_hook;
uint32_t setting_elements[SHELLUI_SETTING_COUNT];
bool setting_fresh[SHELLUI_SETTING_COUNT];
uint32_t payload_elements[640];
uint32_t package_elements[67];
unsigned menu_add_hook, menu_insert_hook;

static bool foreign_menu_item(MonoObject *element) {
  static const char *const ids[] = {"goldhen", "hen", "sistro", "-2-"};
  const std::string id = get_property_value(element, "Id");

  for (const char *foreign : ids)
    if (id == foreign)
      return true;

  return false;
}

static bool drop_menu_item(MonoObject *element) {
  return !stopping() && element && foreign_menu_item(element);
}

uint64_t menu_add_detour(MonoObject *manager, MonoObject *element,
                         MonoString *where) {
  MonoHookScope active;

  if (drop_menu_item(element))
    return 0;

  return original<uint64_t (*)(MonoObject *, MonoObject *, MonoString *)>(
      menu_add_hook)(manager, element, where);
}

uint64_t menu_insert_detour(MonoObject *manager, MonoObject *element,
                            MonoString *where) {
  MonoHookScope active;

  if (drop_menu_item(element))
    return 0;

  return original<uint64_t (*)(MonoObject *, MonoObject *, MonoString *)>(
      menu_insert_hook)(manager, element, where);
}

void set_setting_element_value(MonoObject *element, uint64_t bit) {
  MonoRoot value((MonoObject *)mono_string_new(
      Root_Domain, (shellui_options() & bit) ? "1" : "0"));

  set_property_value(element, "Value", value.get());
}

void open_debug_settings() {
  MonoRoot manager(app_singleton("Sce.Vsh.ShellUI.Settings.Core", "UIManager"));
  MonoClass *push =
      manager.get() ? find_method_class(manager.get(), "Push", 3) : nullptr;

  if (!push) {
    hen_log(FAIL, "[Settings] No Push(xml, root, anim) on the UI manager");
    return;
  }

  Invoke<void>(pui_img, push, manager.get(), "Push",
               mono_string_new(Root_Domain, debug_settings_file()),
               mono_string_new(Root_Domain, debug_settings_root()), 0);
}

void settings_press_detour(MonoObject *instance, MonoObject *element,
                           MonoObject *event) {
  MonoHookScope active;

  if (!stopping() && element) {
    std::string id = get_property_value(element, "Id");

    if (id == "id_nexhen_debug_settings" && debug_row_needs_notice(element)) {
      MonoRoot manager(
          app_singleton("Sce.Vsh.ShellUI.Settings.Core", "UIManager"));
      MonoRoot scene(manager.get() ? get_property_object(
                                         mono_object_get_class(manager.get()),
                                         manager.get(), "CurrentScene")
                                   : nullptr);

      if (debug_settings_pressed(scene.get()))
        open_debug_settings();

      return;
    }

    if (id == "id_remote_play") {
      MonoRoot manager(
          app_singleton("Sce.Vsh.ShellUI.Settings.Core", "UIManager"));
      MonoRoot scene(manager.get() ? get_property_object(
                                         mono_object_get_class(manager.get()),
                                         manager.get(), "CurrentScene")
                                   : nullptr);

      show_remote_play(scene.get(), element);

      return;
    }

    if (queue_package_action(id)) {
      refresh_soon();
      return;
    }

    if (queue_toolbox_action(id)) {
      if (id == "id_clear_pkg_queue")
        refresh_soon();

      return;
    }

    if (queue_cheat_action(id, get_property_value(element, "Value")))
      return;

    if (queue_payload_action(id, get_property_value(element, "Value")))
      return;

    if (apply_overlay_choice(id, get_property_value(element, "Value")))
      return;

    if (uint64_t bit = setting_bit(id)) {
      std::string value = get_property_value(element, "Value");

      if (value == "0" || value == "1")
        queue_setting(bit, value == "1");

      return;
    }

    if (is_toolbox_placeholder(id))
      return;
  }

  original<void (*)(MonoObject *, MonoObject *, MonoObject *)>(
      settings_press_hook)(instance, element, event);
}

uint32_t overlay_list_elements[OVERLAY_DROPDOWN_COUNT];

void set_overlay_list_value(MonoObject *element, const char *id) {
  char value[4];

  snprintf(value, sizeof(value), "%d", overlay_choice_value(id));
  set_property_value(element, "Value", mono_string_new(Root_Domain, value));
}

void settings_create_detour(MonoObject *instance, MonoObject *element,
                            MonoObject *event) {
  MonoHookScope active;

  if (!stopping() && element) {
    std::string id = get_property_value(element, "Id");

    if (uint64_t bit = setting_bit(id)) {
      for (unsigned index = 0; index < SHELLUI_SETTING_COUNT; ++index)
        if (shellui_settings[index].bit == bit) {
          release_handle(&setting_elements[index]);
          setting_elements[index] = mono_gchandle_new(element, 0);
          setting_fresh[index] = true;
          break;
        }

      set_setting_element_value(element, bit);
    } else if (int integer = overlay_integer_index(id); integer >= 0) {
      create_slider_row(element, (unsigned)integer);
    } else if (is_overlay_choice(id)) {
      for (unsigned i = 0; i < OVERLAY_DROPDOWN_COUNT; ++i) {
        if (id != OverlayListId(i))
          continue;

        release_handle(&overlay_list_elements[i]);
        overlay_list_elements[i] = mono_gchandle_new(element, 0);
        set_overlay_list_value(element, OverlayListId(i));
      }
    } else if (is_toolbox_placeholder(id)) {
      Set_Property(mono_object_get_class(element), element, "Enabled", false);
    }
  }

  original<void (*)(MonoObject *, MonoObject *, MonoObject *)>(
      settings_create_hook)(instance, element, event);

  if (!stopping() && element) {
    bool enabled;
    std::string id = get_property_value(element, "Id");
    std::string package_text;

    if (package_element_text(id, package_text)) {
      uint32_t *slot = nullptr;

      for (auto &handle : package_elements) {
        MonoRoot existing(handle_target(handle));

        if (existing.get() && get_property_value(existing.get(), "Id") == id) {
          slot = &handle;
          break;
        }

        if (!existing.get() && !slot)
          slot = &handle;
      }

      if (slot) {
        release_handle(slot);
        *slot = mono_gchandle_new_weakref(element, 0);
      }
    }

    if (is_overlay_choice(id) && overlay_integer_index(id) < 0)
      set_overlay_list_value(element, id.c_str());

    if (is_cheat_page_row(id)) {
      MonoRoot page(get_property_object(mono_object_get_class(element), element,
                                        "Parent"));
      const std::string title = cheat_page_title();

      if (page.get() && get_property_value(page.get(), "Title") != title)
        set_property_value(page.get(), "Title",
                           mono_string_new(Root_Domain, title.c_str()));
    }

    if (payload_toggle_value(id, enabled)) {
      set_property_value(element, "Value",
                         mono_string_new(Root_Domain, enabled ? "1" : "0"));

      uint32_t *slot = nullptr;

      for (auto &handle : payload_elements) {
        MonoObject *existing = handle_target(handle);

        if (existing && get_property_value(existing, "Id") == id) {
          slot = &handle;
          break;
        }

        if (!existing && !slot)
          slot = &handle;
      }

      if (slot) {
        release_handle(slot);
        *slot = mono_gchandle_new(element, 0);
      }
    }
  }
}

#endif

#ifdef __PROSPERO__

static std::string overlay_config_key(const std::string &id) {
  std::string key = id.substr(strlen("id_config_overlay_"));

  if (key == "fahrenheit")
    key = "temps.fahrenheit";

  return "overlay." + key;
}

static std::string service_suffix(const std::string &id) {
  return id.substr(strlen("id_config_services_"));
}

static void set_overlay_bits(unsigned mask, unsigned bits) {
  for (const ShellUISetting &setting : shellui_settings)
    if ((setting.bit & mask) &&
        config_enabled(setting.key) != ((bits & setting.bit) != 0))
      ipc_send(SET_SETTING, {setting.key, (bits & setting.bit) != 0});
}

static unsigned list_choice(const std::string &value) {
  return value.empty() ? 0u : (unsigned)std::atoi(value.c_str());
}

MonoObject *current_setting_page() {
  MonoClass *klass = settings_class("UIManager");

  if (!klass)
    return nullptr;

  MonoObject *manager = Get_Property<MonoObject *>(klass, nullptr, "Instance");

  if (!manager)
    return nullptr;

  return Get_Property<MonoObject *>(klass, manager, "CurrentScene");
}

void open_debug_settings() {
  MonoClass *klass = settings_class("UIManager");
  MonoObject *manager =
      klass ? Get_Property<MonoObject *>(klass, nullptr, "Instance") : nullptr;
  MonoClass *push = manager ? find_method_class(manager, "Push", 3) : nullptr;

  if (!push) {
    hen_log(FAIL, "[Settings] No Push(resource, root, anim) on the UI manager");
    return;
  }

  Invoke<void>(pui_img, push, manager, "Push",
               mono_string_new(Root_Domain, debug_settings_file()),
               mono_string_new(Root_Domain, debug_settings_root()), 0);
}

int on_press_detour(MonoObject *Instance, MonoObject *element, MonoObject *e) {
  if (!Instance || !element)
    return OnPress_orig(Instance, element, e);

  std::string id = get_property_value(element, "Id");

  std::transform(id.begin(), id.end(), id.begin(),
                 [](unsigned char c) { return std::tolower(c); });

  std::string value = get_property_value(element, "Value");

  if (id == "id_nexhen_debug_settings" && debug_row_needs_notice(element)) {
    if (debug_settings_pressed(current_setting_page()))
      open_debug_settings();

    return 0;
  }

  if (id == "triangle") {
    if (open_page == "cheats")
      ipc_send(LIST, {(int32_t)LIST_CHEATS, true});

    rescan_storage_for(open_page);

    if (!open_page.empty())
      queue_page_refresh(element, open_page.c_str());

    return 0;
  }

  if (size_t slider = slider_spec_index(id); slider != SIZE_MAX) {
    focus_slider(slider);

    return 0;
  }

  if (id.starts_with(kPackagePrefix)) {
    for (const pkg_file_ident &pkg : pkg_files) {
      if (pkg.ident != id)
        continue;

      ipc_send(INSTALL_PKG, {pkg.full_path});
      break;
    }
  } else if (id.starts_with(kQueuePrefix)) {
    for (const pkg_file_ident &row : pkg_queue_rows) {
      if (row.ident != id)
        continue;

      if (package_failed(row.full_path))
        ipc_send(INSTALL_PKG, {row.full_path});

      break;
    }
  } else if (id.starts_with("id_config_services_")) {
    ipc_send(SET_SETTING, {"services." + service_suffix(id), value == "1"});
  } else if (id == std::string(kFolderPickPrefix) + "new") {
    pick_new_folder();
  } else if (id.starts_with(kFolderSlotPrefix)) {
    bool editing = folder_draft().edit;

    if (folder_draft_commit())
      close_folder_pages(editing ? 1 : 2);
  } else if (id == "id_button_update_toolbox") {
    ipc_send(ACTION, {(int32_t)ACTION_UPDATE});
  } else if (id == "id_datetime_update") {
    ipc_send(ACTION, {(int32_t)ACTION_SYNC_CLOCK});
  } else if (id == "id_dl_cheats") {
    int32_t source = (int32_t)number_setting(SHELLUI_NUMBER_CHEAT_SOURCE);

    if (!ipc_send(ACTION, {(int32_t)ACTION_CHEAT_DOWNLOAD, source}))
      notify("The cheat download could not start");
  } else if (id == "id_dl_all_cheats") {
    int32_t source = (int32_t)number_setting(SHELLUI_NUMBER_CHEAT_SOURCE);

    if (!ipc_send(ACTION, {(int32_t)ACTION_CHEAT_DOWNLOAD_ALL, source}))
      notify("The cheat download could not start");
  } else if (id == "id_clear_pkg_queue") {
    ipc_send(ACTION, {(int32_t)ACTION_PKG_QUEUE_REMOVE});
    queue_page_refresh(element, "pkg_queue");
  } else if (id.starts_with(kPackageAllPrefix)) {
    ipc_send(INSTALL_PKG, {package_source_root(id)});
    queue_page_refresh(element, open_page.c_str());
  } else if (id.starts_with(kCheatPrefix)) {
    int32_t index = atoi(id.c_str() + strlen(kCheatPrefix));

    if (!ipc_send(ACTION, {(int32_t)ACTION_CHEAT_TOGGLE, index}))
      notify("That cheat could not be applied");
  } else if (id == "id_close_app") {
    if (!ipc_send(EXIT_APP, {}))
      notify("There is no running app to close");
  } else if (id == "id_restart_shellui") {
    ipc_send(ACTION, {(int32_t)ACTION_RESTART_SHELLUI});
  } else if (id == "id_restart_daemon") {
    ipc_send(ACTION, {(int32_t)ACTION_RESTART_DAEMON});
  } else if (id == "id_remote_play") {
    show_remote_play(current_setting_page(), element);
  } else if (id == "id_config_fan_reset") {
    int stock = config_integer("fan.stock", 0);

    if (stock < FAN_TARGET_MIN || stock > FAN_TARGET_MAX) {
      notify("The stock fan target is not known yet");
    } else {
      ipc_send(SET_SETTING, {"fan.target", (int32_t)stock});
      notify("Fan target reset to %d C", stock);
    }
  } else if (int number = number_setting_index(id); number >= 0) {
    save_number_setting(number, list_choice(value));

    if (number == (int)SHELLUI_NUMBER_DEBUG_MENU)
      debug_row_checks = 400;

    if (list_choice(value) && (number == (int)SHELLUI_NUMBER_SHORTCUT_TOOLBOX ||
                               number == (int)SHELLUI_NUMBER_SHORTCUT_CHEATS))
      install_share_hooks();
  } else if (const OverlayList *list = overlay_list(id)) {
    if (list_choice(value) < list->choices)
      set_overlay_bits(list->mask, list->bits(list_choice(value)));
  } else if (id == "id_config_overlay_colors") {
  } else if (id.starts_with("id_config_overlay_")) {
    if (value == "0" || value == "1")
      ipc_send(SET_SETTING, {overlay_config_key(id), value == "1"});
    else
      ipc_send(SET_SETTING, {overlay_config_key(id)});
  } else if (id == "id_config_home_screen_dev_panel") {
    ipc_send(SET_SETTING, {"home_screen.dev_panel"});
  } else if (id == "id_config_disc_close_player") {
    ipc_send(SET_SETTING, {"disc.close_player"});
  } else if (id == "id_config_disc_eject") {
    ipc_send(SET_SETTING, {"disc.eject"});
  } else if (id == "id_config_mounts_external") {
    ipc_send(SET_SETTING, {"mounts.external"});
  } else if (id == "id_config_debug_inject_shellui") {
    ipc_send(SET_SETTING, {"debug.inject_shellui"});
#ifdef __PROSPERO__
  } else if (id == "id_config_debug_dump_rnps") {
    ipc_send(SET_SETTING, {"debug.dump_rnps"});
    dump_rnps_bundles = config_enabled("debug.dump_rnps");
  } else if (id == "id_config_debug_log_regmgr") {
    ipc_send(SET_SETTING, {"debug.log_regmgr"});
    log_regmgr_keys = config_enabled("debug.log_regmgr");
#endif
  } else if (id == "id_config_home_screen_show_title_ids") {
    ipc_send(SET_SETTING, {"home_screen.show_title_ids"});

    bool on = config_enabled("home_screen.show_title_ids");

    if (show_title_ids.exchange(on) != on)
      queue_app_reload(HOMEUI_TITLE_ID);
  } else if (id.starts_with(kAutoPluginPrefix)) {
    for (const pkg_file_ident &row : plugin_rule_rows) {
      if (row.ident != id)
        continue;

      std::vector<plugin_binding> bindings = plugin_bindings();
      std::vector<std::string> titles =
          plugin_auto_titles(plugin_for(bindings, row.file));
      bool on = std::find(titles.begin(), titles.end(), row.full_path) !=
                titles.end();

      ipc_send(SET_PLUGIN, {-1, row.file, !on, row.full_path});
      break;
    }
  } else if (id.starts_with(kPayloadPrefix) ||
             id.starts_with(kAutoPayloadPrefix) ||
             id.starts_with(kPluginPrefix)) {
    if (!xml_files.empty()) {
      for (auto entry : xml_files) {
        if (entry.ident == id) {
          if (!entry.plugin) {
            if (!entry.auto_load) {
              ipc_send(ACTION, {(int32_t)ACTION_LAUNCH_PAYLOAD, entry.file,
                                entry.full_path});
              queue_page_refresh(
                  element, entry.full_path.starts_with(PAYLOAD_MANAGER_DIR)
                               ? "manager_payloads"
                               : "payload_list");
            } else {
              bool on = payload_auto(entry.file);

              ipc_send(SET_PAYLOAD, {entry.file, !on, true});
            }
          } else {
            if (!entry.auto_load) {
              int pid = app_pid();

              if (pid <= 0) {
                notify("Please launch an application first!");
                return OnPress_orig(Instance, element, e);
              }

              const bool enable = value == "1";
              std::string running = app_tid();
              std::vector<plugin_binding> bindings = plugin_bindings();
              const plugin_binding *binding = plugin_for(bindings, entry.file);

              if (enable && !plugin_allows(binding, running)) {
                notify("%s is only for %s", entry.file.c_str(),
                       plugin_titles(binding).c_str());
                return OnPress_orig(Instance, element, e);
              }

              ipc_send(SET_PLUGIN, {pid, entry.file, enable});
            }
          }
        }
      }
    }
  }

  return OnPress_orig(Instance, element, e);
}

int on_pre_create_detour(MonoObject *Instance, MonoObject *element) {
  MonoString *s_MonoText = nullptr;

  if (!Instance || !element)
    return OnPreCreate_orig(Instance, element);

  std::string id = get_property_value(element, "Id");

  std::transform(id.begin(), id.end(), id.begin(),
                 [](unsigned char c) { return std::tolower(c); });

  if (id == "_footer") {
    if (our_settings_page())
      spawn_hint_strip(Instance);
    else
      drop_hint_strip();

    save_sliders();
    slider_probed = false;
    slider_row = -1;
  } else {
    slider_row++;
  }

  if (!set_value_method) {
    MonoAssembly *Legacy_assembly =
        mono_domain_assembly_open(Root_Domain, legacy_dec);

    if (!Legacy_assembly) {
      hen_log(ERROR, "[Version] Could not open the assembly");
      return OnPreCreate_orig(Instance, element);
    }

    MonoImage *leg_img = mono_assembly_get_image(Legacy_assembly);

    if (!leg_img) {
      hen_log(ERROR, "[Version] Could not get the assembly image");
      return OnPreCreate_orig(Instance, element);
    }

    MonoClass *klass = mono_class_from_name(leg_img, UI3_dec, "SettingElement");

    if (!klass) {
      hen_log(ERROR, "[Version] Could not find the settings class");
      return OnPreCreate_orig(Instance, element);
    }

    MonoProperty *s_Property =
        mono_class_get_property_from_name(klass, "Value");

    if (s_Property == NULL) {
      hen_log(ERROR, "[Version] Could not find the version property");
      return OnPreCreate_orig(Instance, element);
    }

    set_value_method = mono_property_get_set_method(s_Property);

    if (set_value_method == NULL) {
      hen_log(ERROR, "[Version] Could not find the version setter");
      return OnPreCreate_orig(Instance, element);
    }
  }

  bool enabled = false;
  int list_val = -1;

  if (id.starts_with("id_config_services_"))
    enabled = config_enabled("services." + service_suffix(id));
  else if (int number = number_setting_index(id); number >= 0)
    list_val = (int)number_setting(number);
  else if (const OverlayList *list = overlay_list(id))
    list_val = (int)list->choice(overlay_settings().options);
  else if (id.starts_with("id_config_overlay_"))
    enabled = config_enabled(overlay_config_key(id));
  else if (id == "id_config_home_screen_dev_panel")
    enabled = config_enabled("home_screen.dev_panel");
  else if (id == "id_config_mounts_external")
    enabled = config_enabled("mounts.external");
  else if (id == "id_config_debug_inject_shellui")
    enabled = config_enabled("debug.inject_shellui");
#ifdef __PROSPERO__
  else if (id == "id_config_debug_dump_rnps")
    enabled = config_enabled("debug.dump_rnps");
  else if (id == "id_config_debug_log_regmgr")
    enabled = config_enabled("debug.log_regmgr");
#endif
  else if (id == "id_config_disc_close_player")
    enabled = config_enabled("disc.close_player");
  else if (id == "id_config_disc_eject")
    enabled = config_enabled("disc.eject");
  else if (id == "id_config_home_screen_show_title_ids")
    enabled = config_enabled("home_screen.show_title_ids");
  else if (id.starts_with(kCheatPrefix))
    enabled = std::find(cheat_enabled_ids.begin(), cheat_enabled_ids.end(),
                        id) != cheat_enabled_ids.end();
  else if (id.starts_with(kAutoPluginPrefix)) {
    for (const pkg_file_ident &row : plugin_rule_rows) {
      if (row.ident != id)
        continue;

      std::vector<plugin_binding> bindings = plugin_bindings();
      std::vector<std::string> titles =
          plugin_auto_titles(plugin_for(bindings, row.file));

      enabled = std::find(titles.begin(), titles.end(), row.full_path) !=
                titles.end();
      break;
    }
  }

  if (!xml_files.empty()) {
    for (auto entry : xml_files) {
      if (entry.ident == id) {
        if (!entry.plugin) {
          if (entry.auto_load) {
            enabled = payload_auto(entry.file);
          } else {
            std::string path = std::string(PAYLOAD_TMP) + entry.file + ".pid";

            if (path_exists(path.c_str()))
              enabled = true;
          }
        } else {
          init_plugins_ini();

          pid_t pid = app_pid();

          bool is_elf =
              (entry.file.length() >= 4 &&
               entry.file.substr(entry.file.length() - 4) == ".elf") ||
              (entry.file.length() >= 5 &&
               entry.file.substr(entry.file.length() - 5) == ".self");

          if (is_elf) {
            enabled = false;
          } else {
            enabled = plugin_loaded(pid, entry.full_path.c_str());
          }
        }
      }
    }
  }

  if (id != "id_config_overlay_colors" &&
      (id.find("_toggle_") != std::string::npos ||
       id.starts_with(kCheatPrefix) || number_setting_index(id) >= 0 ||
       id.starts_with("id_config_services_") ||
       id.starts_with("id_config_overlay_") ||
       id.starts_with("id_config_mounts_") ||
       id.starts_with("id_config_disc_") ||
       id.starts_with("id_config_shortcuts_") ||
       id.starts_with("id_config_home_screen_"))) {
    if (list_val != -1)
      s_MonoText =
          mono_string_new(Root_Domain, std::to_string(list_val).c_str());
    else
      s_MonoText = mono_string_new(Root_Domain, enabled ? "1" : "0");
  }

  if (s_MonoText)
    mono_runtime_invoke(set_value_method, element, (void **)&s_MonoText, NULL);

  size_t slider = slider_spec_index(id);
  int row = slider_row;

  int result = OnPreCreate_orig(Instance, element);

  if (is_qr_row(id))
    create_qr_row(Instance, id);

  if (slider != SIZE_MAX) {
    track_slider_element(slider, element);
    spawn_slider(Instance, slider, row);
  }

  return result;
}

#endif
