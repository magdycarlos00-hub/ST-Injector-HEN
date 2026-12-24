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

#include <sys/syscall.h>
#include <time.h>

#ifdef __ORBIS__

struct shellui_context *api;

extern "C" int __cxa_atexit(void (*)(void *), void *, void *) { return 0; }

extern "C" __attribute__((visibility("default"))) void *
shellui_entry(void *argument) {
  auto *c = static_cast<shellui_context *>(argument);

  api = c;
  c->thr_self_fn(
      reinterpret_cast<long *>(reinterpret_cast<uintptr_t>(c) + 0x800));
  c->pthread_detach_fn(c->pthread_self_fn());
  c->ready = 1;

  uintptr_t attr = 0, thread = 0;
  int result = c->attr_init(&attr);

  if (!result) {
    result = c->attr_stack(&attr, 512 * 1024);

    if (!result)
      result = c->attr_detach(&attr, 1);

    if (!result) {
      c->ready = 2;
      result = c->pthread_create(&thread, &attr, shellui_worker, c,
                                 "nexHEN ShellUI");
    }

    c->attr_destroy(&attr);
  }

  c->create_result = result;

  if (result)
    c->ready = 4;

  return nullptr;
}

#endif

#ifdef __PROSPERO__

bool pre_4xx = false;
bool post_11xx = false;
bool dump_rnps_bundles = false;
bool log_regmgr_keys = false;
std::atomic<bool> show_title_ids{false};

MonoObject *Game = nullptr;

static std::string short_version(const char *full) {
  std::string_view text(full ? full : "");
  size_t dash = text.find('-');

  if (dash != std::string_view::npos) {
    text.remove_prefix(dash + 1);

    size_t next = text.find('-');

    if (next != std::string_view::npos)
      text = text.substr(0, next);
  }

  size_t dot = text.find('.');

  if (dot == std::string_view::npos)
    return std::string(text);

  std::string_view major = text.substr(0, dot);
  std::string_view minor = text.substr(dot + 1);

  while (major.size() > 1 && (major.front() == '0' || major.front() == ' '))
    major.remove_prefix(1);

  size_t next = minor.find('.');

  if (next != std::string_view::npos)
    minor = minor.substr(0, next);

  if (minor.size() > 2)
    minor = minor.substr(0, 2);

  return std::string(major) + "." + std::string(minor);
}

int main() {
  hen_tmp_prepare();
  kill_threads();
  register_thread(pthread_self());
  restore_hooks();

  ipc_auto_revive = true;

  uint8_t probe[0x100];

  has_hv_bypass = (sceKernelMprotect(probe, sizeof(probe), PROT_RWX) == 0);

  OrbisKernelSwVersion sw{};

  sceKernelGetProsperoSystemSwVersion(&sw);

  pre_4xx = (sw.version < 0x4000042);
  post_11xx = (sw.version >= 0x11000000);
  hen_log(INFO, "[ShellUI] Firmware 0x%08x: %s paths, HV bypass %s", sw.version,
          pre_4xx     ? "pre-4.xx"
          : post_11xx ? "11.xx+"
                      : "4.xx-10.xx",
          has_hv_bypass ? "yes" : "no");

  log_regmgr_keys = config_enabled("debug.log_regmgr");

  if (log_regmgr_keys)
    hen_log(INFO, "[RegMgr] debug.log_regmgr is on, logging every registry key "
                  "read");

  dump_rnps_bundles = config_enabled("debug.dump_rnps");

  if (dump_rnps_bundles)
    hen_log(INFO,
            "[RNPS] debug.dump_rnps is on, saving decrypted bundles to %s",
            RNPS_DUMP_DIR);

  show_title_ids = config_enabled("home_screen.show_title_ids");

  Root_Domain = mono_get_root_domain();

  if (!Root_Domain) {
    hen_log(FAIL, "[Mono] No runtime domain");
    return 1;
  }

  mono_thread_attach(Root_Domain);

  system_version_label = short_version(sw.version_str) + " (" NAME " " +
                         version_name + "b" + build_number + ")";

  if (!set_version_string(system_version_label.c_str())) {
    hen_log(ERROR, "[Version] Could not set SystemSoftwareVersionInfo");
    return 1;
  }

  if (!detour_mono_methods()) {
    hen_log(ERROR, "[Mono] Could not install the hooks, exiting");
    return 1;
  }

  MonoClass *LayerManager = mono_class_from_name(
      AppSystem_img, "Sce.Vsh.ShellUI.AppSystem", "LayerManager");

  if (!LayerManager) {
    hen_log(ERROR, "[ShellUI] No LayerManager class, exiting");
    return 1;
  }

  MonoMethod *FindContainerSceneByPath = mono_class_get_method_from_name(
      LayerManager, "FindContainerSceneByPath", 1);

  if (!FindContainerSceneByPath) {
    hen_log(ERROR, "[ShellUI] No LayerManager.FindContainerSceneByPath, "
                   "exiting");
    return 1;
  }

  MonoString *pathArg = mono_string_new(mono_domain_get(), "Game");

  void *args[1];

  args[0] = pathArg;

  MonoObject *exception = nullptr;

  Game =
      mono_runtime_invoke(FindContainerSceneByPath, nullptr, args, &exception);

  if (exception) {
    hen_log(ERROR, "[ShellUI] Looking up the Game scene threw, exiting");
    return 1;
  }

  MonoObject *rootWidget = Get_Property<MonoObject *>(
      pui_img, "Sce.PlayStation.PUI.UI3", "Scene", Game, "RootWidget");

  if (!rootWidget) {
    hen_log(ERROR, "[ShellUI] The Game scene has no root widget, exiting");
    return 1;
  }

  pthread_t thread;

  if (!pthread_create(&thread, NULL, overlay_thread, NULL)) {
    pthread_detach(thread);
    register_thread(thread);
  } else
    hen_log(WARN, "[Overlay] Could not start the sampling thread, the "
                  "overlay readings will not update");

  if (!path_exists(WELCOME_MARKER)) {
    const int sent = notify("Welcome to " NAME_SYM NOTIFY_ACTION
                            "Open The Toolbox" NOTIFY_ACTION "%s",
                            debug_settings_boot_uri());

    if (sent)
      hen_log(ERROR, "[Welcome] The notification was refused (0x%x)",
              (unsigned)sent);
    else
      touch_file(WELCOME_MARKER);
  }

  touch_file(SHELLUI_READY_MARKER);
  hen_log(PASS, "[ShellUI] %s build %s is ready, hooks installed", version_name,
          build_number);

  unload_previous_images();

  while (true) {
    sleep(1);
  }

  return 0;
}

#endif
