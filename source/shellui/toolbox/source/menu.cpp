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
#include "shellui.h"
#include "system_includes.h"
#include "xml.h"

#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "helpers.h"
#include "shellui_hooks.h"
#include "toolbox_internal.h"

#ifdef __PROSPERO__
static void select_row_page(const char *page);
static void note_row(const char *id, float pitch);
#endif

namespace {
#ifdef __PROSPERO__

struct LinkedPage {
  const char *id;
  const char *file;
};

constexpr LinkedPage linked_pages[] = {
    {"id_pkg_installer", "pkg_installer.xml"},
    {"id_pkg_queue", "pkg_queue.xml"},
    {"id_payloads", "payloads.xml"},
    {"id_payload_list", "payload_list.xml"},
    {"id_manager_payloads", "manager_payloads.xml"},
    {"id_auto_payloads", "auto_payloads.xml"},
    {"id_plugins", "plugins.xml"},
    {"id_cheats", "cheats.xml"},
    {"id_config", "config.xml"},
};

struct RowSlot {
  std::string id;
  float pitch;
};

std::map<std::string, std::vector<RowSlot>> row_pages;
std::string current_row_page;

#endif

const char *linked_file(const char *id) {
  if (!strcmp(id, "id_nexhen_debug_settings"))
    return kDebugSettingsFile;

  if (!strcmp(id, "id_overlay_order"))
    return kOverlayOrderFile;

#ifdef __PROSPERO__
  for (const LinkedPage &page : linked_pages)
    if (!strcmp(page.id, id))
      return page.file;
#endif

  return nullptr;
}

std::string fan_reset_text() {
#ifdef __ORBIS__
  unsigned stock = __atomic_load_n(&api->fan_stock, __ATOMIC_ACQUIRE);
#endif
#ifdef __PROSPERO__
  unsigned stock = (unsigned)config_integer("fan.stock", 0);
#endif

  if (stock >= FAN_TARGET_MIN && stock <= FAN_TARGET_MAX)
    return "Back to the stock " + std::to_string(stock) + " °C";

  return "The stock target is not known yet";
}

std::string item_detail(const ToolboxItem &item) {
  if (!strcmp(item.id, "id_config_fan_reset"))
    return fan_reset_text();

#ifdef __ORBIS__
  std::string text;

  if (toolbox_slider_text(item.id, text))
    return text;

  if (is_toolbox_placeholder(item.id))
    return std::string("Placeholder - ") + item.detail;
#endif

  return item.detail;
}

void append_page(XMLDocument &doc, XMLElement *list, const char *page);

static void set_confirm(XMLElement *element, const char *text) {
  element->SetAttribute("confirm", text);
  element->SetAttribute("confirm_phrase", kConfirmPhrase);
}

void append_item(XMLDocument &doc, XMLElement *list, const ToolboxItem &item,
                 int &list_value) {
  const char *file = linked_file(item.id);
  bool section = !strcmp(item.type, "setting_list");
  bool dropdown = !strcmp(item.type, "list");
  bool gated = !strcmp(item.id, "id_nexhen_debug_settings") &&
               !number_setting(SHELLUI_NUMBER_DEBUG_WARNED);

  if (gated)
    file = nullptr;

  XMLElement *element =
      add_row(doc, list,
              file    ? "link"
              : gated ? "button"
                      : item.type,
              item.id, item.title, item_detail(item), icon_for(item));

  if (file) {
    element->SetAttribute("file", file);
    return;
  }

#ifdef __PROSPERO__
  if (gated) {
    element->SetAttribute("confirm", kDebugNoticeText);
    element->SetAttribute("confirm_phrase", "OK");
  }
#endif

  if (!strcmp(item.id, "id_services"))
    element->SetAttribute("initial_focus_to", "id_config_services_elfldr");

  if (!strcmp(item.id, "id_button_update_toolbox"))
    set_confirm(element, update_confirm_text);

  if (!strcmp(item.id, "id_dl_all_cheats"))
    set_confirm(element, "Download every cheat? This can take a while, and "
                         "it keeps going in the background.");

  if (!strcmp(item.type, "list_item"))
    element->SetAttribute("value", list_value++);

#ifdef __ORBIS__
  if (is_toolbox_placeholder(item.id))
    element->SetAttribute("enabled", false);

  if (!strcmp(item.type, "toggle_switch"))
    element->SetAttribute(
        "value", (shellui_options() & setting_bit(item.id)) ? "1" : "0");

  if (dropdown)
    element->SetAttribute("value", is_overlay_choice(item.id)
                                       ? overlay_choice_value(item.id)
                                       : 0);
#endif
#ifdef __PROSPERO__
  if (!strcmp(item.type, "toggle_switch"))
    element->SetAttribute("value", "0");
#endif

  append_about_page(doc, element, item.id);

  if (section || dropdown)
    append_page(doc, element, item.id);
}

void append_page(XMLDocument &doc, XMLElement *list, const char *page) {
  int list_value = 0;

  append_qr_text(doc, list, page);

  if (!strcmp(page, "id_plugins"))
    append_plugins(doc, list);

  if (!strcmp(page, "id_cheats"))
    append_cheats(doc, list);

  if (!strcmp(page, "id_pkg_queue"))
    append_queue(doc, list);

  if (!strcmp(page, "id_payload_list") || !strcmp(page, "id_auto_payloads") ||
      !strcmp(page, "id_manager_payloads"))
    append_payloads(doc, list, !strcmp(page, "id_auto_payloads"),
                    !strcmp(page, "id_manager_payloads"));

#ifdef __PROSPERO__
  const char *tracked = !strcmp(page, "id_config")                  ? "root"
                        : !strcmp(page, "id_config_overlay_colors") ? "colors"
                        : !strcmp(page, "id_system")                ? "system"
                                                                    : nullptr;
#endif

  for (const ToolboxItem &item : toolbox_items) {
    if (strcmp(page, item.parent))
      continue;

    if (!strcmp(item.id, "id_manager_payloads") && !has_manager_payloads())
      continue;

    if (!strcmp(item.id, "id_nexhen_debug_settings") &&
        number_setting(SHELLUI_NUMBER_DEBUG_MENU) == SHELLUI_DEBUG_MENU_OFF)
      continue;

#ifdef __PROSPERO__
    if (tracked) {
      select_row_page(tracked);
      note_row(item.id, icon_for(item) ? kRowPitchTall : kRowPitchCompact);
    }
#endif

    append_item(doc, list, item, list_value);
  }

  if (!strcmp(page, "id_pkg_installer"))
    append_packages(doc, list);

#ifdef __ORBIS__
  if (!strcmp(page, "id_payload_list") || !strcmp(page, "id_auto_payloads") ||
      !strcmp(page, "id_plugins") || !strcmp(page, "id_cheats") ||
      !strcmp(page, "id_pkg_installer") || !strcmp(page, "id_pkg_queue"))
    append_footer(doc, list);
#endif
}
}

#ifdef __ORBIS__

static unsigned drop_rows(XMLElement *parent,
                          const std::vector<const char *> &rows) {
  unsigned dropped = 0;

  for (XMLElement *row = parent->FirstChildElement(); row;) {
    XMLElement *next = row->NextSiblingElement();
    const char *id = row->Attribute("id");
    bool drop = false;

    for (const char *hidden : rows)
      drop = drop || (id && !strcmp(id, hidden));

    if (drop) {
      parent->DeleteChild(row);
      dropped++;
    } else {
      dropped += drop_rows(row, rows);
    }

    row = next;
  }

  return dropped;
}

std::string settings_root_xml(const std::string &stock) {
  XMLDocument doc;

  if (stock.empty() || doc.Parse(stock.c_str(), stock.size()) != XML_SUCCESS)
    return {};

  XMLElement *root = doc.RootElement();
  XMLElement *list = root ? root->FirstChildElement("setting_list") : nullptr;

  if (!list)
    return {};

  XMLElement *debug = nullptr;

  if (shellui_options() & SHELLUI_OPTION_HIDE_PSN)
    drop_rows(list, {"update"});

  for (XMLElement *row = list->FirstChildElement(); row;
       row = row->NextSiblingElement()) {
    const char *id = row->Attribute("id");

    if (id && !strcmp(id, "id_nexhen_toolbox_link"))
      return {};

    if (id && !strcmp(id, "debug_settings"))
      debug = row;
  }

  XMLElement *link = doc.NewElement("link");

  link->SetAttribute("id", "id_nexhen_toolbox_link");
  link->SetAttribute("title", TOOLBOX_TITLE);
  link->SetAttribute("icon", LOGO_URI);
  link->SetAttribute("file", "nexhen_toolbox.xml");

  if (debug) {
    list->InsertAfterChild(debug, link);
    list->DeleteChild(debug);
  } else {
    list->InsertEndChild(link);
  }

  doc.SetBOM(true);

  XMLPrinter printer;

  doc.Print(&printer);

  return printer.CStr();
}

std::string build_toolbox_xml() {
  XMLDocument doc;
  XMLElement *list =
      begin_settings_doc(doc, "id_nexhen_toolbox", TOOLBOX_TITLE);

  list->SetAttribute("icon", LOGO_URI);
  list->SetAttribute("initial_focus_to", "id_pkg_installer");

  append_page(doc, list, "");

  return print_settings_doc(doc);
}

bool toolbox_page_rows(const std::string &page, std::vector<ToolboxRow> &rows,
                       bool any_page) {
  static constexpr const char *dynamic[] = {
      "id_payload_list", "id_manager_payloads", "id_auto_payloads",
      "id_plugins",      "id_cheats",           "id_pkg_installer",
      "id_pkg_queue"};

  const size_t source = strlen(kPackagePagePrefix);
  std::string xml;

  if (!page.compare(0, source, kPackagePagePrefix)) {
    xml = package_source_xml(page.substr(source));
  } else if (!page.compare(0, strlen(kPluginAutoPage), kPluginAutoPage)) {
    xml = plugin_auto_xml(page.substr(strlen(kPluginAutoPage)));
  } else {
    bool known = any_page;

    for (const char *id : dynamic)
      known |= page == id;

    if (known)
      xml = build_toolbox_xml();
  }

  XMLDocument doc;

  if (xml.size() < 3 || doc.Parse(xml.c_str() + 3) != tinyxml2::XML_SUCCESS)
    return false;

  XMLElement *list = nullptr;
  std::vector<XMLElement *> pending{doc.RootElement()};

  while (!pending.empty() && !list) {
    XMLElement *element = pending.back();

    pending.pop_back();

    for (XMLElement *child = element ? element->FirstChildElement() : nullptr;
         child; child = child->NextSiblingElement()) {
      if (strcmp(child->Name(), "setting_list"))
        continue;

      const char *id = child->Attribute("id");

      if (id && page == id) {
        list = child;
        break;
      }

      pending.push_back(child);
    }
  }

  if (!list)
    return false;

  for (XMLElement *child = list->FirstChildElement(); child;
       child = child->NextSiblingElement()) {
    const char *tag = child->Name(), *id = child->Attribute("id");

    if (!id || !strcmp(tag, "footer") || !strcmp(tag, "option") ||
        !strcmp(tag, "navi"))
      continue;

    auto text = [&](const char *name) {
      const char *value = child->Attribute(name);

      return std::string(value ? value : "");
    };

    rows.push_back({tag, id, text("title"), text("second_title"), text("icon"),
                    text("file"), text("confirm")});
  }

  return true;
}

#endif

#ifdef __PROSPERO__

static void reset_rows() {
  row_pages.clear();
  current_row_page = "root";
}

static void select_row_page(const char *page) { current_row_page = page; }

static void note_row(const char *id, float pitch) {
  row_pages[current_row_page].push_back({id, pitch});
}

float row_offset(const std::string &id) {
  for (const auto &page : row_pages) {
    const std::vector<RowSlot> &rows = page.second;
    float y = 0.0f;

    for (size_t i = 0; i < rows.size(); i++) {
      if (rows[i].id == id)
        return y;

      if (i + 1 < rows.size())
        y += (rows[i].pitch + rows[i + 1].pitch) / 2.0f;
    }
  }

  return -1.0f;
}

static void build_page(std::string &xml_string, const char *page,
                       const char *root_id, const char *title) {
  XMLDocument doc;
  XMLElement *list = begin_settings_doc(doc, root_id, title);

  if (!*page)
    list->SetAttribute("initial_focus_to", "id_pkg_installer");

  append_page(doc, list, page);

  xml_string = print_settings_doc(doc);
}

void generate_toolbox_xml(std::string &xml_string) {
  build_page(xml_string, "", "id_debug_settings", TOOLBOX_TITLE);
}

void generate_pkg_installer_xml(std::string &xml_string) {
  build_page(xml_string, "id_pkg_installer", "id_package_installer",
             item_for("id_pkg_installer").title);
}

void generate_pkg_queue_xml(std::string &xml_string) {
  build_page(xml_string, "id_pkg_queue", "id_pkg_queue",
             item_for("id_pkg_queue").title);
}

void generate_payloads_menu_xml(std::string &xml_string) {
  build_page(xml_string, "id_payloads", "id_payloads",
             item_for("id_payloads").title);
}

void generate_payloads_xml(std::string &xml_string, bool auto_load) {
  const char *page = auto_load ? "id_auto_payloads" : "id_payload_list";

  build_page(xml_string, page, page, item_for(page).title);
}

void generate_manager_payloads_xml(std::string &xml_string) {
  build_page(xml_string, "id_manager_payloads", "id_manager_payloads",
             item_for("id_manager_payloads").title);
}

void generate_plugins_xml(std::string &xml_string) {
  build_page(xml_string, "id_plugins", "id_plugins",
             item_for("id_plugins").title);
}

void generate_cheats_xml(std::string &xml_string, bool shortcut) {
  build_page(xml_string, "id_cheats",
             shortcut ? "id_debug_settings" : "id_cheats",
             cheat_page_title().c_str());
}

void generate_config_xml(std::string &xml_string) {
  reset_rows();
  build_page(xml_string, "id_config", "id_config", item_for("id_config").title);
}

static void set_root_list_id(std::string &xml, const char *root_id) {
  size_t list = xml.find("<setting_list ");

  if (list == std::string::npos)
    return;

  size_t open = xml.find("id=\"", list);

  if (open == std::string::npos)
    return;

  open += 4;

  size_t close = xml.find('"', open);

  if (close == std::string::npos)
    return;

  xml.replace(open, close - open, root_id);
}

std::string build_toolbox_page_xml(const std::string &page) {
  std::string xml;

  if (page == kFolderPickPage)
    xml = folder_pick_xml();
  else if (page == kFolderEditPage)
    xml = folder_sort_xml();
  else if (page == "payloads")
    generate_payloads_menu_xml(xml);
  else if (page == "plugins")
    generate_plugins_xml(xml);
  else if (page == "cheats")
    generate_cheats_xml(xml, true);
  else if (page == "pkg")
    generate_pkg_installer_xml(xml);
  else if (page == "config")
    generate_config_xml(xml);
  else
    return "";

  set_root_list_id(xml, "id_debug_settings");

  return xml;
}

std::string build_toolbox_xml_for_root(const char *root_id) {
  std::string xml_string;

  generate_toolbox_xml(xml_string);

  static const char *root_attr = "id=\"id_debug_settings\"";
  size_t pos = xml_string.find(root_attr);

  if (pos != std::string::npos)
    xml_string.replace(pos, strlen(root_attr),
                       "id=\"" + std::string(root_id) + "\"");

  return xml_string;
}

#endif
