/*
Copyright (C) 2025 etaHEN / LightningMods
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

// Ported from etaHEN's shellui/src/homeui_nav_patch.cpp.

#include "globals.h"
#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "hbc.h"
#include "nav_patch.h"
#include "shellui_hooks.h"
#include "utilities.h"

#ifdef __PROSPERO__
using namespace hbc;

namespace {
std::atomic<const char *> g_reload_queue[4];
void (*g_reload_app)(MonoString *title_id) = nullptr;
}

bool patch_toolbox_shortcuts(unsigned char *buffer, int size) {
  if (!buffer || size <= 0)
    return false;

  BufferView payload;

  for (const SourceFormat &format : kSourceFormats) {
    if (locate_payload(buffer, (size_t)size, format.prefix, &payload))
      return patch_source_bundle(payload, format.kind);
  }

  if (locate_payload(buffer, (size_t)size, kHermesMagic, &payload)) {
    if (!range_contains(payload.size, kHbcFileLengthOffset, sizeof(uint32_t)))
      return false;

    size_t length = read_u32le(payload.data + kHbcFileLengthOffset);

    if (length <= kHbcFooterSha1Size || length > payload.size) {
      hen_log(WARN,
              "[RNPS] Hermes bundle declares 0x%lx bytes but 0x%lx are "
              "loaded, leaving it stock",
              (unsigned long)length, (unsigned long)payload.size);
      return false;
    }

    bool home = patch_hbc_homeui(payload);
    bool quick = patch_hbc_quick_entry(payload, length);
    bool settings = patch_hbc_settings(payload, length);

    return home || quick || settings;
  }

  char head[3 * 8 + 1] = {};

  for (int i = 0; i < size && i < 8; ++i)
    snprintf(head + i * 3, 4, " %02x", buffer[i]);

  hen_log(FAIL, "[RNPS] No bundle payload in 0x%x bytes (starts%s)", size,
          head);

  return false;
}

bool is_homeui_nav_uri(const std::string &uri) {
  return uri.rfind(HOMEUI_NAV_URI_PREFIX, 0) == 0;
}

std::string homeui_nav_page(const std::string &uri) {
  if (uri.rfind(HOMEUI_NAV_URI_PREFIX, 0) != 0)
    return "";

  std::string page = uri.substr(strlen(HOMEUI_NAV_URI_PREFIX));

  return page == "1" ? "" : page;
}

bool is_homeui_nav_icon(MonoObject *source) {
  if (!source)
    return false;

  MonoObject *exception = nullptr;
  MonoString *text = mono_object_to_string(source, &exception);

  if (exception || !text)
    return false;

  return Mono_to_String(text).find(HOMEUI_NAV_ICON) != std::string::npos;
}

bool resolve_app_reload(MonoImage *react_common) {
  uint64_t addr =
      get_address_of_method(react_common, "ReactNative.Vsh.Common",
                            "ReactApplicationSceneManager", "ReloadApp", 1);

  if (!addr) {
    hen_log(WARN, "[RNPS] ReloadApp not found, patches wait for each app's "
                  "next reload");
    return false;
  }

  g_reload_app = (void (*)(MonoString *))addr;

  return true;
}

void queue_app_reload(const char *title_id) {
  for (auto &slot : g_reload_queue) {
    const char *queued = slot.load();

    if (queued && strcmp(queued, title_id) == 0)
      return;
  }

  for (auto &slot : g_reload_queue) {
    const char *empty = nullptr;

    if (slot.compare_exchange_strong(empty, title_id)) {
      return;
    }
  }

  hen_log(WARN, "[RNPS] Reload queue full, dropping %s", title_id);
}

void run_pending_app_reloads() {
  for (auto &slot : g_reload_queue) {
    if (!slot.load(std::memory_order_relaxed))
      continue;

    const char *title_id = slot.exchange(nullptr);

    if (!title_id || !g_reload_app)
      continue;

    MonoString *id = mono_string_new(Root_Domain, title_id);

    if (!id) {
      hen_log(ERROR,
              "[RNPS] Could not allocate the %s title id, not "
              "reloading",
              title_id);
      continue;
    }

    g_reload_app(id);
  }
}

#endif
