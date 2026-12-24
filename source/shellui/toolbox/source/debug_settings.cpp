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

#include "shellui.h"
#include "system_includes.h"
#include "xml.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "toolbox_internal.h"
#include "utilities.h"

static constexpr unsigned kDebugNoticeLimit = 36000;
static constexpr int kDebugOpenDelay = 12;
static constexpr unsigned kDebugRepressFrames = 45;

static uint32_t debug_dialog = 0;
static bool debug_dialog_shown = false;
static unsigned debug_dialog_frames = 0;
static int debug_open_delay = 0;

const char *debug_settings_file() { return kDebugSettingsFile; }

const char *debug_settings_root() {
#ifdef __PROSPERO__
  if (number_setting(SHELLUI_NUMBER_DEBUG_MENU) == SHELLUI_DEBUG_MENU_MINI)
    return toolbox_entry_id;
#endif

  return kDebugSettingsRoot;
}

bool debug_row_needs_notice(MonoObject *element) {
  MonoObject *data =
      element
          ? get_property_object(mono_object_get_class(element), element, "Data")
          : nullptr;

  return data && get_property_value(data, "File").empty();
}

bool debug_settings_pressed(MonoObject *scene) {
  if (number_setting(SHELLUI_NUMBER_DEBUG_WARNED))
    return true;

#ifdef __PROSPERO__
  save_number_setting(SHELLUI_NUMBER_DEBUG_WARNED, 1);

  return true;
#endif

  if (debug_open_delay)
    return false;

  if (debug_dialog) {
    if (debug_dialog_frames < kDebugRepressFrames)
      return false;

    release_handle(&debug_dialog);
    save_number_setting(SHELLUI_NUMBER_DEBUG_WARNED, 1);

    return true;
  }

  MonoObject *dialog =
      show_message_dialog(scene, "Debug Settings", kDebugNoticeText, "OK");

  if (!dialog) {
    save_number_setting(SHELLUI_NUMBER_DEBUG_WARNED, 1);
    ui_notify(kDebugNoticeText);
    return true;
  }

  debug_dialog = mono_gchandle_new(dialog, 0);
  debug_dialog_shown = false;
  debug_dialog_frames = 0;

  return false;
}

bool debug_notice_accepted() {
  if (debug_open_delay)
    return --debug_open_delay == 0;

  if (!debug_dialog)
    return false;

  MonoObject *dialog = handle_target(debug_dialog);
  int answer = message_dialog_answer(dialog, debug_dialog_shown);

  if (answer < 0 && ++debug_dialog_frames < kDebugNoticeLimit)
    return false;

  release_handle(&debug_dialog);

  if (answer != 1)
    return false;

  save_number_setting(SHELLUI_NUMBER_DEBUG_WARNED, 1);
  debug_open_delay = kDebugOpenDelay;

  return false;
}

#ifdef __PROSPERO__

namespace {
constexpr const char *kDebugGameFile = "stock_debug_settings_game.xml";
}

std::string stock_debug_xml(const std::string &stock) {
  XMLDocument doc;

  if (stock.empty() || doc.Parse(stock.c_str(), stock.size()) != XML_SUCCESS)
    return {};

  static constexpr std::string_view game = "debug_settings_game.xml";
  std::vector<XMLElement *> pending{doc.RootElement()};
  bool changed = false;

  while (!pending.empty()) {
    XMLElement *element = pending.back();

    pending.pop_back();

    for (XMLElement *child = element ? element->FirstChildElement() : nullptr;
         child; child = child->NextSiblingElement()) {
      const char *file = child->Attribute("file");

      if (file && std::string_view(file).ends_with(game)) {
        child->SetAttribute("file", kDebugGameFile);
        changed = true;
      }

      pending.push_back(child);
    }
  }

  if (!changed)
    return {};

  XMLPrinter printer;

  doc.Print(&printer);

  return printer.CStr();
}

#endif
