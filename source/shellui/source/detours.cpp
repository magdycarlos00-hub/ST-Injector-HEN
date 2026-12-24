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

#ifdef __PROSPERO__

#include "config.h"
#include "ipc.h"
#include "log.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

#include "core.h"
#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "helpers.h"
#include "nav_patch.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "utilities.h"

static inline bool require_image(const char *name, MonoImage **out) {
  *out = get_dll_image(name);

  if (!*out) {
    hen_log(ERROR, "[Mono] Failed to get image: %s", name);
    return false;
  }

  return true;
}

struct ImageReq {
  const char *name;
  MonoImage **out;
};

template <typename T>
static bool detour_mono_method(MonoImage *image, const char *namesp,
                               const char *klass, const char *method,
                               int param_count, T &original, void *hook) {
  uint64_t addr =
      get_address_of_method(image, namesp, klass, method, param_count);

  if (!addr) {
    hen_log(ERROR, "[Mono] Method not found: %s.%s::%s", namesp, klass, method);
    return false;
  }

  void *tramp = detour_function(addr, hook);

  if (!tramp) {
    hen_log(ERROR, "[Mono] Detour failed: %s.%s::%s", namesp, klass, method);
    return false;
  }

  original = reinterpret_cast<T>(tramp);

  return true;
}

static void hook_title_id_setting() {
  intptr_t regmgr_call = find_symbol(
      {"libkernel_sys.sprx", "libkernel.sprx", "libkernel_web.sprx"},
      "__sys_regmgr_call");
  intptr_t get_int = find_symbol({"libSceRegMgr.sprx"}, "sceRegMgrGetInt");

  if (!regmgr_call || !get_int) {
    hen_log(ERROR,
            "[TitleIDs] Registry functions not found (0x%lx, 0x%lx), "
            "title IDs can't be shown",
            (unsigned long)regmgr_call, (unsigned long)get_int);
    return;
  }

  sys_regmgr_call = (decltype(sys_regmgr_call))regmgr_call;

  if (!detour_function((uint64_t)get_int, (void *)&sceRegMgrGetInt_Hook))
    hen_log(ERROR, "[TitleIDs] Could not hook sceRegMgrGetInt at 0x%lx",
            (unsigned long)get_int);
}

bool install_share_hooks() {
  static bool installed = false;

  if (installed)
    return true;

  MonoImage *capture_menu = get_dll_image(capture_menu_dll);

  if (!capture_menu) {
    hen_log(ERROR, "[Shortcut] %s is not loaded", capture_menu_dll);
    return false;
  }

  const char *capture_ns = "Sce.Vsh.ShellUI.CaptureMenu";
  bool share_tap = detour_mono_method(capture_menu, capture_ns, "EventManager",
                                      "OnShareButton", 1, OnShareButton_orig,
                                      (void *)&on_share_button_detour);
  bool share_hold =
      detour_mono_method(capture_menu, capture_ns, "CaptureController",
                         "CaptureScreen", 5, CaptureScreen_orig,
                         (void *)&capture_screen_detour) ||
      detour_mono_method(capture_menu, capture_ns, "CaptureController",
                         "CaptureScreen", 4, CaptureScreenOld_orig,
                         (void *)&capture_screen_old_detour);

  installed = share_tap || share_hold;

  return installed;
}

bool detour_mono_methods() {
  MonoImage *leg_img = nullptr;
  MonoImage *mscorelib_image = nullptr;
  MonoImage *REACTPUI_img = nullptr;
  MonoImage *image_core = nullptr;
  MonoImage *capture_menu = nullptr;
  MonoImage *lnc_img = nullptr;
  MonoImage *react_common_img = nullptr;
  MonoImage *ReactNativeShellAppReactNativeShellApp_img = nullptr;
  MonoImage *AppInstallUtil_img = nullptr;
  MonoImage *sysbridge_img = nullptr;

  ImageReq images[] = {
      {legacy_dec, &leg_img},
      {mscorlib_dll, &mscorelib_image},
      {reactpui_dll, &REACTPUI_img},
      {appsystem_dll, &AppSystem_img},
      {core_dll, &image_core},
      {capture_menu_dll, &capture_menu},
      {"Sce.Vsh.LncUtilWrapper.dll", &lnc_img},
      {"ReactNative.Vsh.Common.dll", &react_common_img},
      {"Sce.Vsh.ShellUI.ReactNativeShellApp.dll",
       &ReactNativeShellAppReactNativeShellApp_img},
      {"Sce.Vsh.AppInstUtilWrapper.dll", &AppInstallUtil_img},
      {"Sce.Vsh.SysBridge.dll", &sysbridge_img},
      {"Sce.PlayStation.PUI.dll", &pui_img},
  };

  for (const auto &img : images) {
    if (!require_image(img.name, img.out)) {
      return false;
    }
  }

  MonoImage *react_modules_img = nullptr;

  if (require_image(react_modules_dll, &react_modules_img) &&
      detour_mono_method(react_modules_img, info_module_namespace, info_module,
                         sw_version_sync, 0, GetSystemSoftwareVersionSync_orig,
                         (void *)&system_version_detour))
    hen_log(INFO, "[Version] System software reads %s",
            system_version_label.c_str());

  if (!detour_mono_method(AppSystem_img, appsystem_namespace, boot_helper,
                          boot_method, 3, bootHelper_orig,
                          (void *)&boot_helper_detour) &&
      !detour_mono_method(AppSystem_img, appsystem_namespace, boot_helper,
                          boot_method, 2, bootHelperOld_orig,
                          (void *)&boot_helper_old_detour))
    hen_log(WARN, "[Mono] BootHelper.Boot is unavailable; toolbox and folder "
                  "links fall back to the system");

  detour_mono_method(AppSystem_img, appsystem_namespace, "PowerManager",
                     "Terminate", 0, PowerTerminate_orig,
                     (void *)&power_terminate_detour);

  if (!detour_mono_method(ReactNativeShellAppReactNativeShellApp_img,
                          "ReactNative.Modules.ShellUI.HomeUI", "OptionMenu",
                          "createJson", 8, createJson_orig,
                          (void *)&create_json_detour))
    return false;

  if (number_setting(SHELLUI_NUMBER_SHORTCUT_TOOLBOX) ||
      number_setting(SHELLUI_NUMBER_SHORTCUT_CHEATS))
    install_share_hooks();

  const char *assembly_class = pre_4xx ? "Assembly" : RuntimeAssembly_dec;

  if (!detour_mono_method(mscorelib_image, sys_reflection_dec, assembly_class,
                          GetManifestResourceStream_dec, 1,
                          GetManifestResourceStream_orig,
                          (void *)&manifest_stream_detour))
    return false;

  bool full_gate = detour_mono_method(
      leg_img, "Sce.Vsh.ShellUI.Settings.Sbl", "SblWrapper",
      "SblRcMgrIsAllowDebugMenuForSettings", 0, SblAllowDebugMenu_orig,
      (void *)&sbl_debug_menu_detour);
  bool mini_gate = detour_mono_method(
      leg_img, "Sce.Vsh.ShellUI.Settings.Sbl", "SblWrapper",
      "SblRcMgrIsAllowMinimumDebugMenuForSettings", 0,
      SblAllowMinimumDebugMenu_orig, (void *)&sbl_minimum_debug_menu_detour);

  if (!full_gate || !mini_gate)
    hen_log(WARN, "[Settings] Debug menu gates: full %s, mini %s",
            full_gate ? "hooked" : "not available",
            mini_gate ? "hooked" : "not available");

  if (!detour_mono_method(leg_img, UI3_dec, SettingsPage_dec, onpressed_method,
                          2, OnPress_orig, (void *)&on_press_detour))
    return false;

  if (!detour_mono_method(leg_img, UI3_dec, SettingsPage_dec, oncreating_method,
                          1, OnPreCreate_orig, (void *)&on_pre_create_detour))
    return false;

  if (!detour_mono_method(leg_img, UI3_dec, SettingsPlugin_dec, cxml_dec, 1,
                          CxmlUri_orig, (void *)&cxml_uri_detour))
    hen_log(FAIL, "[Toolbox] No icon resolver hook, so no toolbox icons");

  bool decrypt_hooked = detour_mono_method(
      REACTPUI_img, security_namespace, bundle_decryptor, decrypt_method, 5,
      CallDecrypt_orig, (void *)&call_decrypt_detour);

  if (!decrypt_hooked) {
    std::string where;
    uint64_t addr =
        find_method_in_image(REACTPUI_img, decrypt_method, 5, &where);

    if (addr) {
      void *tramp = detour_function(addr, (void *)&call_decrypt_detour);

      if (tramp) {
        CallDecrypt_orig = reinterpret_cast<decltype(CallDecrypt_orig)>(tramp);
        decrypt_hooked = true;
        hen_log(WARN,
                "[RNPS] Decrypt hooked through %s, found by a search of "
                "the image",
                where.c_str());
      }
    }
  }

  if (!decrypt_hooked) {
    intptr_t ioctl_addr = find_symbol(
        {"libkernel_sys.sprx", "libkernel.sprx", "libkernel_web.sprx"},
        "ioctl");

    if (ioctl_addr &&
        detour_function((uint64_t)ioctl_addr, (void *)&ioctl_detour)) {
      decrypt_hooked = true;
      hen_log(ERROR, "[RNPS] Managed decrypt is gone, watching ioctl instead");
    }
  }

  if (!decrypt_hooked) {
    hen_log(FAIL, "[RNPS] No decrypt hook, so no toolbox on the home screen or "
                  "quick menu");
  } else {
    const char *view_ns = "ReactNative.Views.UI3.View";

    SetInvertedIconSource =
        (decltype(SetInvertedIconSource))get_address_of_method(
            REACTPUI_img, view_ns, "ReactButtonShadowNode",
            "SetinvertedIconSource", 1);

    if (SetInvertedIconSource)
      detour_mono_method(REACTPUI_img, view_ns, "ReactButtonShadowNode",
                         "SetIconSource", 1, SetIconSource_orig,
                         (void *)&set_icon_source_detour);
    else
      hen_log(WARN, "[HomeUI] SetinvertedIconSource not found, the top-nav "
                    "button may go blank when focused");

    if (!hook_rn_scripts(REACTPUI_img))
      hen_log(FAIL, "[Folders] No RunScript hook, so no home screen folders");

    if (resolve_app_reload(react_common_img)) {
      if (!rn_scripts_adopted()) {
        queue_app_reload(HOMEUI_TITLE_ID);
        queue_app_reload(CONTROL_CENTER_TITLE_ID);
      }
    }
  }

  if (post_11xx) {
    MonoImage *newtonsoft_img =
        get_dll_image("Newtonsoft.Json.PlayStation.dll");

    if (newtonsoft_img) {
      detour_mono_method(newtonsoft_img, "Newtonsoft.Json.Linq", "JToken",
                         "ToString", 0, JToken_ToString_orig,
                         (void *)&jtoken_to_string_detour);

      detour_mono_method(newtonsoft_img, "Newtonsoft.Json", "JsonConvert",
                         "SerializeObject", 1, JsonConvert_SerializeObject_orig,
                         (void *)&json_serialize_detour);
    } else
      hen_log(ERROR, "[Mono] Newtonsoft.Json.PlayStation.dll not found");
  }

  hook_title_id_setting();

  if (!detour_mono_method(pui_img, "Sce.PlayStation.PUI", "Application",
                          "Update", 0, OnRender_orig,
                          (void *)&on_render_detour))
    return false;

  return true;
}

#endif
