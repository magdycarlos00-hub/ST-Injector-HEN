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
#include "system_includes.h"
#include "xml.h"

#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "toolbox_internal.h"

#ifdef __PROSPERO__

static std::string folder_games(const std::vector<std::string> &titles) {
  constexpr size_t kShown = 4;
  std::string text =
      std::to_string(titles.size()) + (titles.size() == 1 ? " game" : " games");

  for (size_t i = 0; i < titles.size() && i < kShown; i++)
    text += (i ? ", " : " · ") + titles[i];

  if (titles.size() > kShown)
    text += " +" + std::to_string(titles.size() - kShown);

  return text;
}

std::string folder_pick_xml() {
  XMLDocument doc;
  XMLElement *list = begin_settings_doc(doc, "id_folder_pick", "Add to Folder");
  std::vector<FolderSummary> folders = folder_list();

  add_row(doc, list, "button", std::string(kFolderPickPrefix) + "new",
          "Add to New Folder", "", "folder_add");

  bool any = false;

  for (const FolderSummary &folder : folders)
    any = any || folder_matches_pick(folder);

  if (any)
    add_label(doc, list, "id_folder_existing", "Add to Existing Folder");

  for (size_t i = 0; i < folders.size(); i++) {
    if (!folder_matches_pick(folders[i]))
      continue;

    XMLElement *row =
        add_row(doc, list, "link", kFolderPickPrefix + std::to_string(i),
                folders[i].name, folder_games(folders[i].titles), "folder");

    row->SetAttribute("file",
                      (kFolderSortFile + std::to_string(i) + ".xml").c_str());
  }

  return print_settings_doc(doc);
}

static std::string appmeta_icon(const std::string &title) {
  return doubled_slashes("/user/appmeta/" + title + "/icon0.png");
}

static std::string title_name(const std::string &title) {
  static std::map<std::string, std::string> names;

  if (!names.count(title)) {
    for (const InstalledTitle &known : read_title_list())
      names[known.id] = known.name;

    if (!names.count(title) || names[title].empty())
      names[title] = title;
  }

  return names[title];
}

std::string folder_sort_xml() {
  XMLDocument doc;
  FolderDraftView draft = folder_draft();
  XMLElement *list =
      begin_settings_doc(doc, kFolderSortPage,
                         draft.edit ? "Edit Folder" : "Add to Existing Folder");

  if (!draft.active) {
    add_label(doc, list, "id_folder_draft_none",
              "Choose the game again with Add to Folder in its Options menu.");
    return print_settings_doc(doc);
  }

  for (size_t i = 0; i < draft.titles.size(); i++) {
    const std::string &title = draft.titles[i];
    std::string second = title + (title == draft.added ? " · New" : "");
    XMLElement *row =
        add_row(doc, list, "button", kFolderSlotPrefix + std::to_string(i),
                title_name(title), second, nullptr);

    row->SetAttribute("icon", appmeta_icon(title).c_str());
  }

  return print_settings_doc(doc);
}

#endif
