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
#include "shellui.h"
#include "system_includes.h"
#include "xml.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "toolbox_internal.h"

int number_setting_index(const std::string &id) {
  for (unsigned i = 0; i < SHELLUI_NUMBER_COUNT; i++)
    if (shellui_numbers[i].id[0] && id == shellui_numbers[i].id)
      return (int)i;

  return -1;
}

unsigned number_setting(unsigned index) {
  if (index >= SHELLUI_NUMBER_COUNT)
    return 0;

#ifdef __ORBIS__
  return shellui_number_value(index);
#endif
#ifdef __PROSPERO__
  const ShellUINumber &entry = shellui_numbers[index];
  const int fallback = config_default_number(entry.key);
  int value = config_integer(entry.key, fallback);

  return value < 0 || (unsigned)value > entry.maximum ? (unsigned)fallback
                                                      : (unsigned)value;
#endif
}

void save_number_setting(unsigned index, unsigned value) {
  if (index >= SHELLUI_NUMBER_COUNT || value > shellui_numbers[index].maximum)
    return;

#ifdef __ORBIS__
  queue_number(index, value);
#endif
#ifdef __PROSPERO__
  ipc_send(SET_SETTING,
           {std::string(shellui_numbers[index].key), (int32_t)value});
#endif
}

bool is_overlay_order_resource(const std::string &resource) {
  return resource.ends_with(std::string(".") + kOverlayOrderFile);
}

int overlay_row_number(const std::string &id) {
  const size_t length = strlen(kOverlayRowPrefix);

  if (id.size() <= length || id.size() > length + 2 ||
      id.compare(0, length, kOverlayRowPrefix))
    return -1;

  for (size_t i = length; i < id.size(); i++)
    if (id[i] < '0' || id[i] > '9')
      return -1;

  return atoi(id.c_str() + length);
}

std::string overlay_order_xml() {
  XMLDocument doc;
  XMLElement *list =
      begin_settings_doc(doc, kOverlayOrderPage, "Display Order");
  const OverlaySettings settings = overlay_settings();
  unsigned rows[overlay_row_count];

  overlay_order_rows(settings.order, rows);

  for (unsigned slot = 0; slot < overlay_row_count; slot++) {
#ifdef __ORBIS__
    const unsigned number = rows[slot];
#endif
#ifdef __PROSPERO__
    const unsigned number = slot + 1;
#endif

    add_row(doc, list, "button", kOverlayRowPrefix + std::to_string(number),
            overlay_row_title(rows[slot]),
            overlay_row_shown(rows[slot], settings.options)
                ? "Shown in the overlay"
                : "Turned off",
            "overlay");
  }

#ifdef __ORBIS__
  append_footer(doc, list);
#endif

  return print_settings_doc(doc);
}

#ifdef __ORBIS__

bool is_overlay_choice(const std::string &id) {
  return overlay_list(id) || number_setting_index(id) >= 0 ||
         overlay_integer_index(id) >= 0;
}

int overlay_integer_index(const std::string &id) {
  for (unsigned i = 0; i < SHELLUI_INTEGER_COUNT; ++i)
    if (id == shellui_integer_settings[i].id)
      return i;

  return -1;
}

int overlay_choice_value(const std::string &id) {
  int integer = overlay_integer_index(id);

  if (integer >= 0)
    return shellui_integer_value(integer);

  if (const OverlayList *list = overlay_list(id))
    return list->choice(shellui_options());

  if (int number = number_setting_index(id); number >= 0)
    return number_setting(number);

  return -1;
}

bool apply_overlay_choice(const std::string &id, const std::string &value) {
  if (!is_overlay_choice(id))
    return false;

  int integer = overlay_integer_index(id);

  if (integer >= 0) {
    if (value.empty() || value.size() > 3)
      return true;

    unsigned number = 0;

    for (char digit : value) {
      if (digit < '0' || digit > '9')
        return true;

      number = number * 10 + digit - '0';
    }

    if (number >= shellui_integer_settings[integer].minimum &&
        number <= shellui_integer_settings[integer].maximum)
      queue_integer_setting(integer, number);

    return true;
  }

  if (int number = number_setting_index(id); number >= 0) {
    if (value.size() == 1 && value[0] >= '0' &&
        unsigned(value[0] - '0') <= shellui_numbers[number].maximum)
      save_number_setting(number, value[0] - '0');

    return true;
  }

  const OverlayList *list = overlay_list(id);

  if (value.size() != 1 || value[0] < '0' ||
      unsigned(value[0] - '0') >= list->choices)
    return true;

  unsigned bits = list->bits(value[0] - '0');

  for (const ShellUISetting &setting : shellui_settings)
    if (setting.bit & list->mask)
      queue_setting(setting.bit, (bits & setting.bit) != 0);

  return true;
}

#endif
