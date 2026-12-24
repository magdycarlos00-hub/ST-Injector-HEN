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
#include "globals.h"
#include "ipc.h"
#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "nav_patch.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "ui.h"
#include "utilities.h"

namespace {
constexpr const char *kBoardId = "id_qr_board";

struct QrCode {
  const char *file;
  const char *title;
  float source;
};

constexpr QrCode qr_codes[] = {
    {"qr_donate.png", "Send a donation", 125.0f},
    {"qr_issues.png", "Report an issue", 125.0f},
    {"qr_discord.png", "Join the Discord", 125.0f},
};

constexpr unsigned qr_count = sizeof(qr_codes) / sizeof(qr_codes[0]);
constexpr float kCenterFirst = 480.0f;
constexpr float kCenterStep = 480.0f;

#ifdef __ORBIS__
#define QR_URI_PREFIX "file:///user"

constexpr float kScale = 2.0f;
constexpr float kCodeY = 195.0f;
constexpr float kTitleY = 150.0f;
constexpr float kTitleSize = 28.0f;
constexpr float kTitleWidth = 360.0f;
#endif
#ifdef __PROSPERO__
#define QR_URI_PREFIX ""

constexpr float kScale = 2.4f;
constexpr float kCodeY = 230.0f;
constexpr float kTitleY = 176.0f;
constexpr float kTitleSize = 34.0f;
constexpr float kTitleWidth = 440.0f;
#endif
}

bool is_qr_row(const std::string &id) { return id == kBoardId; }

bool create_qr_row(MonoObject *element, const std::string &id) {
  if (!is_qr_row(id))
    return true;

  MonoClass *scene_class = find_property_class(element, "RootWidget");
  MonoObject *root =
      scene_class
          ? Get_Property<MonoObject *>(scene_class, element, "RootWidget")
          : nullptr;

  if (!root) {
    hen_log(WARN, "[Qr] No page to draw on (%s)",
            mono_class_get_name(mono_object_get_class(element)));
    return false;
  }

  if (MonoClass *finder = find_method_class(root, "FindChildByName", 1))
    if (Invoke<MonoObject *>(pui_img, finder, root, "FindChildByName",
                             mono_string_new(Root_Domain, kBoardId)))
      return true;

  bool complete = true;

  for (unsigned i = 0; i < qr_count; ++i) {
    float size = qr_codes[i].source * kScale;
    float center = kCenterFirst + kCenterStep * i;
    std::string name = "id_qr_code" + std::to_string(i);
    std::string uri = std::string(QR_URI_PREFIX ICONS_DIR) + qr_codes[i].file;
    MonoRoot image(create_image(name.c_str(), center - size / 2, kCodeY, size,
                                size, uri.c_str()));

    if (!image.get() || !widget_append_child(root, image.get())) {
      hen_log(WARN, "[Qr] %s could not be drawn", qr_codes[i].file);
      complete = false;
    }

    std::string title_id = "id_qr_title" + std::to_string(i);
    MonoObject *font = create_ui_font((int)kTitleSize, 0, 0);
#ifdef __ORBIS__
    MonoRoot title(create_label(title_id.c_str(), center - kTitleWidth / 2,
                                kTitleY, qr_codes[i].title, font, 1, 0, 1.0f,
                                1.0f, 1.0f, 1.0f));
#endif
#ifdef __PROSPERO__
    MonoRoot title(create_label_ui3(title_id.c_str(), center - kTitleWidth / 2,
                                    kTitleY, qr_codes[i].title, font, 1.0f,
                                    1.0f, 1.0f, 1.0f));
#endif

    if (title.get()) {
      MonoClass *klass = mono_object_get_class(title.get());

      Set_Property(klass, title.get(), "FitWidthToText", false);
      Set_Property(klass, title.get(), "Width", kTitleWidth);
      Set_Property(klass, title.get(), "HorizontalAlignment", 1);
    }

    if (!title.get() || !widget_append_child(root, title.get())) {
      hen_log(WARN, "[Qr] Title %u could not be drawn", i);
      continue;
    }
  }

  if (!complete)
    return false;

#ifdef __ORBIS__
  MonoRoot marker(create_label(kBoardId, 0.0f, 0.0f, "",
                               create_ui_font(1, 0, 0), 0, 0, 0.0f, 0.0f, 0.0f,
                               0.0f));
#endif
#ifdef __PROSPERO__
  MonoRoot marker(create_label_ui3(kBoardId, 0.0f, 0.0f, "",
                                   create_ui_font(1, 0, 0), 0.0f, 0.0f, 0.0f,
                                   0.0f));
#endif

  if (marker.get())
    widget_append_child(root, marker.get());

  return true;
}

void sync_qr_page(MonoObject *scene, const std::string &page) {
  static unsigned tries;

  if (page != "id_qr_support") {
    tries = 0;
    return;
  }

  if (!scene || tries >= 8)
    return;

  tries = create_qr_row(scene, kBoardId) ? 8 : tries + 1;
}
