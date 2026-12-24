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

#include "globals.h"
#include "ipc.h"
#include "system_includes.h"
#include "xml.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "shellui_hooks.h"
#include "toolbox_internal.h"

namespace {
constexpr size_t kMaxCheats = 128;

struct CheatRow {
  int index;
  bool enabled;
  std::string name;
  std::string description;
  std::string file;
};

std::string cheat_tab;

#ifdef __PROSPERO__
std::vector<std::string> cheat_tab_files;
#endif

std::vector<CheatRow> cheat_rows() {
  std::vector<CheatRow> rows;

  for (const std::string &line : split_lines(daemon_list(LIST_CHEATS))) {
    std::vector<std::string> fields = split_fields(line, 5);

    if (fields.empty() || fields[0].empty() || fields[2].empty())
      continue;

    rows.push_back({(int)strtoul(fields[0].c_str(), nullptr, 10),
                    fields[1] == "1", fields[2], fields[3], fields[4]});
  }

  return rows;
}

std::vector<std::string> cheat_files(const std::vector<CheatRow> &rows) {
  std::vector<std::string> files;

  for (const CheatRow &row : rows)
    if (std::find(files.begin(), files.end(), row.file) == files.end())
      files.push_back(row.file);

  return files;
}

std::vector<std::string> current_cheat_files() {
#ifdef __ORBIS__
  return cheat_files(cheat_rows());
#endif
#ifdef __PROSPERO__
  return cheat_tab_files;
#endif
}

size_t cheat_tab_index(const std::vector<std::string> &files) {
  auto found = std::find(files.begin(), files.end(), cheat_tab);

  return found == files.end() ? 0 : found - files.begin();
}
}

void append_cheats(XMLDocument &doc, XMLElement *list) {
  bool running = game_running();

#ifdef __PROSPERO__
  cheat_tab_files.clear();
  cheat_enabled_ids.clear();

  if (!running) {
    list->SetAttribute("initial_focus_to", "id_config_cheats_source");
    return;
  }
#endif

  const std::vector<CheatRow> rows = cheat_rows();
  const std::vector<std::string> files = cheat_files(rows);
  const size_t tab = cheat_tab_index(files);
  std::string first;
  size_t count = 0;

#ifdef __PROSPERO__
  cheat_tab_files = files;

  for (const CheatRow &row : rows)
    if (row.enabled)
      cheat_enabled_ids.push_back(kCheatPrefix + std::to_string(row.index));
#endif

  if (files.size() > 1)
    add_label(doc, list, "id_cheats_tab",
              files[tab] + "  \xC2\xB7  " + std::to_string(tab + 1) + " of " +
                  std::to_string(files.size()),
              true);

  for (const CheatRow &row : rows) {
    if (count >= kMaxCheats)
      break;

    if (row.file != files[tab])
      continue;

    const std::string id = kCheatPrefix + std::to_string(row.index);
    bool enabled = row.enabled;

#ifdef __ORBIS__
    cheat_toggle_value(id, enabled);
#endif

    add_row(doc, list, "toggle_switch", id, row.name, row.description, "cheats")
        ->SetAttribute("value", enabled ? "1" : "0");

    if (first.empty())
      first = id;

    count++;
  }

  if (!count && running)
    add_label(doc, list, "id_cheats_empty",
              "No cheats cached for this game. Use Download Cheats below to "
              "fetch them.",
              true);

#ifdef __PROSPERO__
  if (!first.empty())
    list->SetAttribute("initial_focus_to", first.c_str());
#endif
}

size_t cheat_tab_count() { return current_cheat_files().size(); }

bool step_cheat_tab(int direction) {
  const std::vector<std::string> files = current_cheat_files();

  if (files.size() < 2)
    return false;

  cheat_tab =
      files[(cheat_tab_index(files) + files.size() + direction) % files.size()];

  return true;
}

std::string cheat_page_title() {
  std::string tid = running_title_id();

  return tid.empty() ? std::string(NAME_SYM " Cheats")
                     : NAME_SYM " Cheats - " + tid;
}

#ifdef __ORBIS__

bool cheat_index(const std::string &id, int &index) {
  const size_t length = strlen(kCheatPrefix);

  if (id.size() <= length || id.size() > length + 4 ||
      id.compare(0, length, kCheatPrefix))
    return false;

  index = 0;

  for (size_t i = length; i < id.size(); ++i) {
    if (id[i] < '0' || id[i] > '9')
      return false;

    index = index * 10 + (id[i] - '0');
  }

  return true;
}

bool cheat_catalogue_value(int index, bool &enabled) {
  for (const CheatRow &row : cheat_rows())
    if (row.index == index) {
      enabled = row.enabled;
      return true;
    }

  return false;
}

bool cheat_toggle_value(const std::string &id, bool &enabled) {
  int index;

  if (!cheat_index(id, index))
    return false;

  return pending_cheat_value(index, enabled) ||
         cheat_catalogue_value(index, enabled);
}

bool is_cheat_page_row(const std::string &id) {
  return id.compare(0, strlen(kCheatPrefix), kCheatPrefix) == 0 ||
         id == "id_cheats_tab" || id == "id_cheats_empty" ||
         id == "id_dl_cheats" || id == "id_dl_all_cheats";
}

#endif
