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

unsigned pad_event_hook;
static unsigned shortcut_pending;
unsigned home_pending;
static unsigned pad_args_known;
static uint64_t pad_device_value, pad_user_value;
static constexpr unsigned kHomeDelayFrames = 30;
static constexpr unsigned kHomeFallbackFrames = 60;

constexpr int kPadEventPsTap = 5;
constexpr int kPadEventPsDouble = 7;
constexpr int kPadEventShare = 8;
constexpr int kPadEventShareHold = 9;
constexpr int kPadEventShareDouble = 77;
constexpr unsigned kShortcutToolbox = 1;
constexpr unsigned kShortcutCheats = 2;

uint64_t pad_event_detour(uint64_t event, uint64_t b, uint64_t c, uint64_t d,
                          uint64_t e, uint64_t f) {
  MonoHookScope active;
  const unsigned trigger =
      (int)event == kPadEventShareHold     ? SHELLUI_SHORTCUT_HOLD
      : (int)event == kPadEventShare       ? SHELLUI_SHORTCUT_TAP
      : (int)event == kPadEventShareDouble ? SHELLUI_SHORTCUT_DOUBLE
      : (int)event == kPadEventPsDouble    ? SHELLUI_SHORTCUT_PS
                                           : 0;

  if (trigger && !stopping()) {
    unsigned wanted =
        shellui_number_value(SHELLUI_NUMBER_SHORTCUT_CHEATS) == trigger
            ? kShortcutCheats
        : shellui_number_value(SHELLUI_NUMBER_SHORTCUT_TOOLBOX) == trigger
            ? kShortcutToolbox
            : 0;

    if (wanted) {
      __atomic_store_n(&shortcut_pending, wanted, __ATOMIC_RELEASE);
      return 0;
    }
  }

  if ((int)event == 5 || (int)event == kPadEventPsDouble || event == 181 ||
      event == 182) {
    __atomic_store_n(&pad_device_value, c, __ATOMIC_RELAXED);
    __atomic_store_n(&pad_user_value, d, __ATOMIC_RELAXED);
    __atomic_store_n(&pad_args_known, 1u, __ATOMIC_RELEASE);
  }

  return original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t)>(pad_event_hook)(event, b, c, d, e, f);
}

static int top_menu_focused() {
  const void *table = mono_image_get_table_info(AppSystem_img, 2);
  int rows = table ? mono_table_info_get_rows(table) : 0;

  for (int row = 0; row < rows; ++row) {
    MonoClass *klass =
        mono_class_get(AppSystem_img, 0x02000000 | (uint32_t)(row + 1));
    const char *type = klass ? mono_class_get_name(klass) : nullptr;

    if (!type || strcmp(type, "AreaManager"))
      continue;

    void *iterator = nullptr;

    while (MonoMethod *method = mono_class_get_methods(klass, &iterator)) {
      const char *name = mono_method_get_name(method);
      MonoMethodSignature *signature = mono_method_signature(method);
      uint32_t iflags = 0;

      if (!name || strcmp(name, "IsTopMenuLayerFocused") || !signature ||
          mono_signature_get_param_count(signature) ||
          !(mono_method_get_flags(method, &iflags) & 0x10))
        continue;

      MonoObject *exception = nullptr;
      MonoObject *result =
          mono_runtime_invoke(method, nullptr, nullptr, &exception);

      if (exception || !result)
        return -1;

      return *(bool *)mono_object_unbox(result) ? 1 : 0;
    }
  }

  return -1;
}

void run_shortcut() {
  if (__atomic_load_n(&home_pending, __ATOMIC_ACQUIRE)) {
    static unsigned waited;

    ++waited;

    if (waited >= kHomeDelayFrames &&
        __atomic_load_n(&pad_args_known, __ATOMIC_ACQUIRE)) {
      const uint64_t device =
          __atomic_load_n(&pad_device_value, __ATOMIC_RELAXED);
      const uint64_t user = __atomic_load_n(&pad_user_value, __ATOMIC_RELAXED);

      __atomic_store_n(&home_pending, 0, __ATOMIC_RELEASE);

      if (top_menu_focused() == 1) {
        return;
      }

      original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t)>(pad_event_hook)(kPadEventPsTap, 0x2e,
                                                       device, user, 0x2e, 0);
    } else if (waited >= kHomeFallbackFrames) {
      __atomic_store_n(&home_pending, 0, __ATOMIC_RELEASE);

      if (top_menu_focused() == 1) {
        return;
      }

      int handle = sceKernelLoadStartModule("libSceUserService.sprx", 0,
                                            nullptr, 0, 0, 0);
      void *address = nullptr;
      int found =
          handle < 0 ? handle
                     : sceKernelDlsym(handle, "sceUserServiceGetForegroundUser",
                                      &address);
      int user = -1;
      int result =
          (!found && address) ? ((int (*)(int *))address)(&user) : found;

      if (user == -1 || result)
        hen_log(FAIL, "[Home] Cannot replay without a user id");
      else
        original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t)>(pad_event_hook)(
            kPadEventPsTap, 0x2e, 0x30300, (uint64_t)user, 0x2e, 0);
    }
  }

  unsigned wanted = __atomic_exchange_n(&shortcut_pending, 0, __ATOMIC_ACQ_REL);

  if (!wanted || !boot_and_add)
    return;

  MonoRoot uri((MonoObject *)mono_string_new(
      Root_Domain,
      wanted == kShortcutCheats
          ? "pssettings:play?mode=settings&function=nexhen_toolbox&"
            "section=cheats"
          : "pssettings:play?mode=settings&function=nexhen_toolbox"));
  bool ok =
      uri.get() && boot_and_add((MonoString *)uri.get(), nullptr, nullptr);

  if (!ok)
    hen_log(FAIL, "[Shortcut] Settings launch failed");
}

bool home_finished() {
  return !__atomic_load_n(&home_pending, __ATOMIC_ACQUIRE);
}

#endif

#ifdef __PROSPERO__

constexpr int kCaptureQuick = 0;

static void *open_uri_thread(void *arg) {
  std::string *uri = static_cast<std::string *>(arg);
  launch_by_uri(uri->c_str());

  delete uri;

  return nullptr;
}

static bool run_share_shortcut(unsigned trigger) {
  const char *uri = number_setting(SHELLUI_NUMBER_SHORTCUT_CHEATS) == trigger
                        ? NAME "?Cheats"
                    : number_setting(SHELLUI_NUMBER_SHORTCUT_TOOLBOX) == trigger
                        ? HOMEUI_NAV_URI
                        : nullptr;

  if (!uri)
    return false;

  std::string *copy = new std::string(uri);
  pthread_t thread;

  if (pthread_create(&thread, nullptr, open_uri_thread, copy)) {
    delete copy;
    return false;
  }

  pthread_detach(thread);

  return true;
}

void on_share_button_detour(MonoObject *data) {
  if (run_share_shortcut(SHELLUI_SHORTCUT_TAP))
    return;

  OnShareButton_orig(data);
}

void capture_screen_detour(MonoObject *instance, int user, long device,
                           int type, MonoString *format, MonoObject *capacity) {
  if (type == kCaptureQuick && run_share_shortcut(SHELLUI_SHORTCUT_HOLD))
    return;

  CaptureScreen_orig(instance, user, device, type, format, capacity);
}

void capture_screen_old_detour(MonoObject *instance, int user, long device,
                               int type, MonoObject *capacity) {
  if (type == kCaptureQuick && run_share_shortcut(SHELLUI_SHORTCUT_HOLD))
    return;

  CaptureScreenOld_orig(instance, user, device, type, capacity);
}

#endif
