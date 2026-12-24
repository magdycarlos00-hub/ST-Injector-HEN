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

#include "system.h"
#include "config.h"
#include "ipc.h"
#include "log.h"
#include "payload.h"
#include "process.h"
#include "sdk_defs.h"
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

unsigned power_terminate_hook;

void power_terminate_detour() {
  MonoHookScope active;

  notify_rest_prepare();
  original<void (*)()>(power_terminate_hook)();
}

#endif

#ifdef __PROSPERO__

static const unsigned long kRnpsDecryptIoctl = 0x5203;
static const int kRnpsBundleMax = 64 * 1024 * 1024;

MonoString *system_version_detour(MonoObject *Instance) {
  if (!GetSystemSoftwareVersionSync_orig)
    return nullptr;

  MonoString *result = GetSystemSoftwareVersionSync_orig(Instance);

  if (system_version_label.empty())
    return result;

  return mono_string_new(Root_Domain, system_version_label.c_str());
}

void power_terminate_detour() {
  if (!ipc_send(ACTION, {(int32_t)ACTION_PREPARE_REST}))
    hen_log(ERROR, "[Rest] The daemon did not answer");

  PowerTerminate_orig();
}

void call_decrypt_detour(MonoArray *bundleData, int bundleOffset,
                         int bundleSize, int *payloadOffset,
                         int *realPayloadSize) {
  if (!bundleData || !payloadOffset || !realPayloadSize)
    return;

  CallDecrypt_orig(bundleData, bundleOffset, bundleSize, payloadOffset,
                   realPayloadSize);

  if (bundleOffset < 0 || bundleSize <= 0 ||
      (uintptr_t)bundleOffset + bundleSize > mono_array_length(bundleData))
    return;

  unsigned char *bundle = (unsigned char *)mono_array_addr_with_size(
      bundleData, sizeof(unsigned char), bundleOffset);

  if (dump_rnps_bundles)
    dump_rnps_bundle(bundle, bundleSize);

  if (patch_toolbox_shortcuts(bundle, bundleSize))
    return;

  int payload = *payloadOffset;

  if (payload < 0 || *realPayloadSize < 0 ||
      payload > bundleSize - *realPayloadSize)
    return;

  patch_bundle_strings(bundle + payload, realPayloadSize, *realPayloadSize);
}

int ioctl_detour(int fd, unsigned long request, void *argp) {
  int ret = (int)__syscall(SYS_ioctl, fd, request, argp);

  if (ret != 0 || (request & 0xFFFF) != kRnpsDecryptIoctl || !argp)
    return ret;

  rnps_decrypt_args *args = (rnps_decrypt_args *)argp;

  if (!args->buffer || args->size <= 0 || args->size > kRnpsBundleMax)
    return ret;

  if (dump_rnps_bundles)
    dump_rnps_bundle((const unsigned char *)args->buffer, args->size);

  if (!patch_toolbox_shortcuts((unsigned char *)args->buffer, args->size))
    patch_bundle_strings((unsigned char *)args->buffer, &args->size,
                         args->size);

  return ret;
}

static void log_regmgr_key(long key, int value) {
  if (!log_regmgr_keys)
    return;

  static std::mutex lock;
  static std::vector<uint32_t> seen;

  uint32_t token = (uint32_t)key;

  {
    std::lock_guard<std::mutex> guard(lock);

    if (std::find(seen.begin(), seen.end(), token) != seen.end())
      return;

    seen.push_back(token);
  }

  hen_log(INFO, "[RegMgr] Key 0x%08x read as %d", token, value);
}

int sceRegMgrGetInt_Hook(long key, int *value) {
  const long kGetInt = 2;
  const int kErrorBadRegId = (int)0x800D0203;

  if ((uint32_t)key == REGMGR_KEY_HOME_TITLE_IDS) {
    bool on = show_title_ids.load(std::memory_order_relaxed);

    if (on) {
      if (value)
        *value = 1;

      return 0;
    }
  }

  int result = 0;

  if (sys_regmgr_call(kGetInt, key, &result, value, sizeof(int)) != 0)
    return kErrorBadRegId;

  if (result == 0 && value)
    log_regmgr_key(key, *value);

  return result;
}

void set_icon_source_detour(MonoObject *Instance, MonoObject *source) {
  if (SetIconSource_orig)
    SetIconSource_orig(Instance, source);

  if (!Instance || !SetInvertedIconSource || !is_homeui_nav_icon(source))
    return;

  static std::atomic<bool> mirroring{false};

  if (mirroring.exchange(true))
    return;

  SetInvertedIconSource(Instance, source);
  mirroring = false;
}

#endif
