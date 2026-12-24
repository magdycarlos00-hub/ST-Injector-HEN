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

static MonoThread *worker_thread;

bool (*boot_and_add)(MonoString *, void *, void *);

enum { kGateAny, kGateFull, kGateMini, kGateStore, kGateCount };

static uint32_t debug_gates[kGateCount];

void sync_debug_gates() {
  unsigned menu = shellui_number_value(SHELLUI_NUMBER_DEBUG_MENU);

  __atomic_store_n(&debug_gates[kGateAny], menu != SHELLUI_DEBUG_MENU_OFF,
                   __ATOMIC_RELEASE);
  __atomic_store_n(&debug_gates[kGateFull], menu == SHELLUI_DEBUG_MENU_FULL,
                   __ATOMIC_RELEASE);
  __atomic_store_n(&debug_gates[kGateMini], menu == SHELLUI_DEBUG_MENU_MINI,
                   __ATOMIC_RELEASE);
  __atomic_store_n(&debug_gates[kGateStore],
                   menu != SHELLUI_DEBUG_MENU_OFF ||
                       (shellui_options() & SHELLUI_OPTION_HIDE_PSN),
                   __ATOMIC_RELEASE);
}

static void gate_patch(code_patch &patch, unsigned gate) {
  unsigned char code[10] = {0xa1, 0, 0, 0, 0, 0, 0, 0, 0, 0xc3};
  uintptr_t address = (uintptr_t)&debug_gates[gate];

  memcpy(code + 1, &address, sizeof(address));
  patch.original.hook_len = sizeof(code);
  memset(patch.replacement, 0, sizeof(patch.replacement));
  memcpy(patch.replacement, code, sizeof(code));
}

static bool add_debug_export(const char *symbol, unsigned gate) {
  void *address = nullptr;
  int result = sceKernelDlsym(0x2001, symbol, &address);

  if (result || !address || api->feature_count == SHELLUI_FEATURE_MAX)
    return false;

  auto &feature = features()[api->feature_count++];

  feature = {};
  feature.kind = 2;
  feature.code.patch.original.address = (uintptr_t)address;
  gate_patch(feature.code.patch, gate);

  return true;
}

bool add_feature(MonoImage *image, const char *space, const char *klass,
                 const char *method, int argc, void *callback,
                 unsigned *index) {
  uintptr_t address = get_address_of_method(image, space, klass, method, argc);

  if (!address || api->feature_count == SHELLUI_FEATURE_MAX)
    return false;

  for (unsigned i = 0; i < api->feature_count; ++i)
    if (features()[i].code.patch.original.address == address)
      return false;

  unsigned slot = api->feature_count++;
  auto &feature = features()[slot];

  feature = {};
  feature.kind = callback ? 1 : 2;
  feature.code.patch.original.address = address;

  if (callback)
    feature.code.hook.destination = (uintptr_t)callback;
  else {
    static const unsigned char return_true[] = {0xb8, 1, 0, 0, 0, 0xc3};

    feature.code.patch.original.hook_len = sizeof(return_true);
    memcpy(feature.code.patch.replacement, return_true, sizeof(return_true));
  }

  if (index)
    *index = slot;

  return true;
}

static bool add_gate(MonoImage *image, const char *space, const char *klass,
                     const char *method, unsigned gate) {
  unsigned index;

  if (!add_feature(image, space, klass, method, 0, nullptr, &index))
    return false;

  gate_patch(features()[index].code.patch, gate);

  return true;
}

static bool replace_method(MonoImage *image, const char *space,
                           const char *klass, const char *method, int argc,
                           void *callback) {
  unsigned index;

  if (!add_feature(image, space, klass, method, argc, nullptr, &index))
    return false;

  auto &patch = features()[index].code.patch;
  static const uint8_t jump[] = {0xff, 0x25, 0, 0, 0, 0};

  patch.original.hook_len = sizeof(jump) + sizeof(callback);
  memcpy(patch.replacement, jump, sizeof(jump));
  memcpy(patch.replacement + sizeof(jump), &callback, sizeof(callback));

  return true;
}

static bool queue_toolbox_hooks(MonoImage *corlib) {
  api->feature_version = SHELLUI_FEATURE_VERSION;
  api->feature_count = 0;

  auto *kernel = get_dll_image("Sce.Vsh.KernelSysWrapper.dll");
  auto *platform = get_dll_image("/app0/psm/Application/platform.dll");
  auto *boot_class =
      mono_class_from_name(AppSystem_img, appsystem_namespace, "BootHelper");
  auto *boot_method = find_method(boot_class, "BootAndAdd", 3);

  boot_and_add = boot_method ? (decltype(boot_and_add))mono_aot_get_method(
                                   Root_Domain, boot_method)
                             : nullptr;

  if (!boot_and_add || !MemoryStream_IO) {
    hen_log(FAIL,
            "[Toolbox] BootHelper.BootAndAdd %s, MemoryStream %s; no toolbox",
            boot_and_add ? "found" : "missing",
            MemoryStream_IO ? "found" : "missing");
    return false;
  }

  sync_debug_gates();

  bool ok = add_debug_export("sceKernelGetUtokenStoreModeForRcmgr", kGateStore);

  ok &= add_debug_export("sceKernelGetDebugMenuModeForRcmgr", kGateFull);

  if (!add_debug_export("sceKernelGetDebugMenuMiniModeForRcmgr", kGateMini))
    hen_log(WARN, "[DebugSettings] No mini menu gate on this firmware");

  add_feature(kernel, "Sce.Vsh", "KernelSysWrapper", "IsDevKit", 0, nullptr);
  add_feature(AppSystem_img, "Sce.Vsh.ShellUI.DebugSystem", "KeyMonitorTask",
              "IsDebugMenuEnable", 0, nullptr);
  add_gate(platform, "Sce.Vsh.ShellUI.Settings.Sbl", "SblWrapper",
           "SblRcMgrIsAllowDebugMenuForSettings", kGateFull);
  add_gate(platform, "Sce.Vsh.ShellUI.Settings.Sbl", "SblWrapper",
           "SblRcMgrIsAllowMinimumDebugMenuForSettings", kGateAny);
  ok &= add_feature(corlib, "System.Reflection", "Assembly",
                    "GetManifestResourceStream", 1,
                    (void *)&resource_stream_detour, &resource_hook);
  ok &= add_feature(AppSystem_img, "Sce.Vsh.ShellUI", "SettingsApplication",
                    "StartSettingsPage", 0, (void *)&start_settings_detour,
                    &start_settings_hook);
  ok &= add_feature(AppSystem_img, "Sce.Vsh.ShellUI.TopMenu", "TopMenuPlugin",
                    "GetString", 2, (void *)&top_menu_string_detour,
                    &topmenu_string_hook);
  ok &= add_feature(AppSystem_img, "Sce.Vsh.ShellUI.TopMenu", "TopMenuPlugin",
                    "setImage", 6, (void *)&top_menu_image_detour,
                    &topmenu_image_hook);
  ok &= replace_method(AppSystem_img, "Sce.Vsh.ShellUI.TopMenu",
                       "SystemAreaIconPSPlus", "LaunchPlugin", 0,
                       (void *)&ps_plus_launch_detour);

  if (!replace_method(AppSystem_img, "Sce.Vsh.ShellUI.TopMenu",
                      "SystemAreaIconPSPlus", "get_LaunchUrl", 0,
                      (void *)&ps_plus_launch_url_detour))
    hen_log(WARN, "[Toolbox] PS Plus launch address unavailable; the shortcut "
                  "relies on LaunchPlugin");
  ok &= add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Settings.SettingsRoot",
                    "SettingsRootHandler", "OnPress", 2,
                    (void *)&settings_press_detour, &settings_press_hook);
  ok &= add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Settings.SettingsRoot",
                    "SettingsRootHandler", "OnPreCreate", 2,
                    (void *)&settings_create_detour, &settings_create_hook);

  if (!add_feature(AppSystem_img, "Sce.Vsh.ShellUI.TopMenu",
                   "SystemAreaPluginBase", "setOfflinePanel", 1,
                   (void *)&offline_panel_detour, &offline_panel_hook))
    hen_log(WARN, "[Home] SystemAreaPluginBase.setOfflinePanel unavailable; "
                  "the top bar keeps its sign-in message");

  MonoImage *accessor_img = get_dll_image("Sce.Vsh.Accessor.Db.dll");

  if (!add_feature(accessor_img, "Sce.Vsh.Accessor.Db", "AppBrowseItemAccessor",
                   "BuildWhereClause", 1, (void *)&home_where_detour,
                   &home_where_hook) &&
      !add_feature(accessor_img, "Sce.Vsh.Accessor.Db", "AppBrowseItemAccessor",
                   "BuildWhereClause", 0, (void *)&home_where_old_detour,
                   &home_where_old_hook)) {
    hen_log(WARN, "[Home] AppBrowseItemAccessor.BuildWhereClause unavailable; "
                  "the home row keeps its PSN tiles");

    for (int argc = 0; argc <= 4; ++argc) {
      std::string where;

      if (find_method_in_image(accessor_img, "BuildWhereClause", argc, &where))
        hen_log(INFO,
                "[Home] Sce.Vsh.Accessor.Db.dll has %s with %d "
                "argument(s)",
                where.c_str(), argc);
    }
  }

  if (!add_feature(AppSystem_img, "Sce.Vsh.ShellUI.TopMenu",
                   "SystemAreaPluginPSPlus", "Create", 0,
                   (void *)&ps_plus_panel_detour, &ps_plus_text_hook))
    hen_log(WARN, "[Toolbox] SystemAreaPluginPSPlus.Create unavailable; the "
                  "toolbox keeps the PS Plus caption");

  if (!add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Library", "FilterListPanel",
                   "SetFocus", 1, (void *)&library_focus_detour,
                   &library_focus_hook))
    hen_log(WARN, "[Home] FilterListPanel.SetFocus unavailable; the Library "
                  "keeps Purchased");

  if (!add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Library", "FilterListPanel",
                   "AddFilter", 1, (void *)&library_add_detour,
                   &library_add_hook))
    hen_log(WARN, "[Home] FilterListPanel.AddFilter unavailable");

  if (!add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Library", "FilterListPanel",
                   "SetAreaFocus", 3, (void *)&library_area_detour,
                   &library_area_hook))
    hen_log(WARN, "[Home] FilterListPanel.SetAreaFocus unavailable");

  if (!add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Settings.Core",
                   "SettingList", "AddListItem", 1,
                   (void *)&settings_row_detour, &settings_row_hook))
    hen_log(WARN, "[Settings] SettingList.AddListItem unavailable; PSN rows "
                  "stay in Settings");

  if (!add_feature(AppSystem_img, "Sce.Vsh.ShellUI.QuickMenu",
                   "CustomMenuAddDeletePanel", "SetupPanel", 0,
                   (void *)&quick_menu_items_detour, &quick_menu_items_hook))
    hen_log(WARN, "[QuickMenu] CustomMenuAddDeletePanel.SetupPanel "
                  "unavailable; Menu Items keeps its PSN entries");

  add_feature(AppSystem_img, appsystem_namespace, "PowerManager", "Terminate",
              0, (void *)&power_terminate_detour, &power_terminate_hook);

  if (!add_feature(AppSystem_img, "Sce.Vsh.ShellUI.PadInternal", "PadInfo",
                   "PostEvent", 4, (void *)&pad_event_detour, &pad_event_hook))
    hen_log(WARN,
            "[Shortcut] PadInfo.PostEvent unavailable; no Share shortcut");

  auto *option_class = mono_class_from_name(
      AppSystem_img, "Sce.Vsh.ShellUI.Library", "OptionMenuFactory");
  auto *option_method = find_method(option_class, "Add", 5);

  option_add = option_method ? (decltype(option_add))mono_aot_get_method(
                                   Root_Domain, option_method)
                             : nullptr;

  bool option_quit =
      option_add && add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Library",
                                "OptionMenuFactory", "AddQuitApplication", 1,
                                (void *)&option_quit_detour, &option_quit_hook);
  bool option_build =
      option_add &&
      add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Library", "OptionMenuFactory",
                  "Build", 0, (void *)&option_build_detour, &option_build_hook);

  if (!option_quit || !option_build)
    hen_log(WARN, "[Cheats] Options menu entry is incomplete or unavailable");

  if (option_add && !add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Library",
                                 "OptionMenuFactory", "Add", 5,
                                 (void *)&option_add_detour, &option_add_hook))
    hen_log(WARN, "[Options] Entries from other tools cannot be filtered here");

  bool menu_add =
      add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Settings.Core", "UIManager",
                  "AddMenuItem", 2, (void *)&menu_add_detour, &menu_add_hook);
  bool menu_insert = add_feature(
      AppSystem_img, "Sce.Vsh.ShellUI.Settings.Core", "UIManager",
      "InsertMenuItem", 2, (void *)&menu_insert_detour, &menu_insert_hook);

  if (!menu_add || !menu_insert)
    hen_log(WARN, "[Settings] Rows from other tools cannot be filtered here");

  static const char *const debug_options[] = {
      "AddDebugCheck",
      "AddDebugCheckDisc",
      "AddDebugCheckShareFactoryThemes",
      "AddDebugDelete",
      "AddDebugPlayGo",
      "AddDebugGenerateCoreFile",
      "AddDebugChangeCurrentSlotNumber",
      "AddDebugSavedataManagement",
  };

  for (const char *method : debug_options)
    add_feature(AppSystem_img, "Sce.Vsh.ShellUI.Library", "OptionMenuFactory",
                method, 0, nullptr);

  if (!ok)
    hen_log(WARN, "[Toolbox] Required method missing; leaving entry unchanged");

  if (ok)
    queue_quick_menu_hooks();

  return ok;
}

static bool set_ui_detour(MonoImage *image, const char *namesp,
                          const char *klass, const char *method,
                          int param_count, void *hook) {
  uint64_t address =
      get_address_of_method(image, namesp, klass, method, param_count);

  if (!address || !hook)
    return false;

  api->ui_target = address;
  api->ui_callback = (uintptr_t)hook;

  return true;
}

bool install_mono_hooks() {
  Root_Domain = mono_get_root_domain();

  if (!Root_Domain || !(worker_thread = mono_thread_attach(Root_Domain))) {
    hen_log(FAIL, "[Mono] No runtime domain");
    return false;
  }

  AppSystem_img = get_dll_image("/app0/psm/Application/app.exe");
  pui_img = get_dll_image("Sce.PlayStation.PUI.dll");

  if (!pui_img) {
    pui_img = get_dll_image("Sce.PlayStation.HighLevel.UI2.dll");

    if (pui_img) {
      hen_log(WARN, "[Mono] No Sce.PlayStation.PUI.dll, using "
                    "Sce.PlayStation.HighLevel.UI2 for every widget");
      pui_root = pui_ui2 = pui_ui3 = "Sce.PlayStation.HighLevel.UI2";
    }
  }

  MonoImage *corlib = mono_get_corlib();

  MemoryStream_IO =
      corlib ? mono_class_from_name(corlib, "System.IO", "MemoryStream")
             : nullptr;

  if (!AppSystem_img || !pui_img) {
    hen_log(WARN, "[Mono] ShellUI/PUI assembly unavailable: app.exe %s, PUI %s",
            AppSystem_img ? "found" : "missing", pui_img ? "found" : "missing");

    static const char *const known[] = {"app",
                                        "Sce.PlayStation.PUI",
                                        "Sce.PlayStation.Core",
                                        "Sce.PlayStation.Orbis",
                                        "Sce.Vsh",
                                        "Sce.Vsh.ShellUI.Legacy",
                                        "mscorlib",
                                        "System"};

    for (const char *name : known)
      hen_log(INFO, "[Mono] Assembly %s is %s", name,
              mono_domain_assembly_open(Root_Domain, name) ? "loaded"
                                                           : "not loaded");

    return false;
  }

  if (!queue_toolbox_hooks(corlib))
    api->feature_count = 0;

  if (!set_ui_detour(pui_img, pui_root, "Application", "Update", 0,
                     (void *)&on_render_detour)) {
    hen_log(WARN, "[Mono] Application.Update unavailable");
    return false;
  }

  __atomic_store_n(&home_pending, 1, __ATOMIC_RELEASE);
  hen_log(INFO, "[Mono] Queued %u feature hook(s) and the UI update hook",
          (unsigned)api->feature_count);

  return true;
}

void shutdown_mono() {
  if (worker_thread) {
    mono_thread_detach(worker_thread);
    worker_thread = nullptr;
  }
}

#endif
