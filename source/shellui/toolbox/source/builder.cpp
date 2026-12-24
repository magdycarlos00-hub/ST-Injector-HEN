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
#include "process.h"
#include "system_includes.h"
#include "xml.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "toolbox_internal.h"

namespace {
#ifdef __ORBIS__
constexpr const char *kSettingsPlugin = "settings_root_plugin";

std::string hex_id(const char *prefix, const std::string &text) {
  static const char hex[] = "0123456789abcdef";
  std::string id = prefix;

  for (unsigned char c : text) {
    id += hex[c >> 4];
    id += hex[c & 15];
  }

  return id;
}
#endif

#ifdef __PROSPERO__
constexpr const char *kSettingsPlugin = "debug_settings_plugin";
#endif

void set_icon(XMLElement *element, const char *name) {
  element->SetAttribute("icon", icon_path(name).c_str());
}
}

std::vector<std::string> split_lines(const std::string &blob) {
  std::vector<std::string> lines;

  for (size_t pos = 0; pos < blob.size();) {
    size_t nl = blob.find('\n', pos);

    lines.push_back(blob.substr(pos, nl == std::string::npos ? std::string::npos
                                                             : nl - pos));
    pos = nl == std::string::npos ? blob.size() : nl + 1;
  }

  return lines;
}

std::vector<std::string> split_fields(const std::string &line, size_t want) {
  std::vector<std::string> fields;
  size_t pos = 0;

  while (fields.size() + 1 < want) {
    size_t tab = line.find('\t', pos);

    if (tab == std::string::npos)
      return {};

    fields.push_back(line.substr(pos, tab - pos));
    pos = tab + 1;
  }

  fields.push_back(line.substr(pos));

  return fields;
}

std::string daemon_list(int command) {
#ifdef __ORBIS__
  switch (command) {
  case LIST_CHEATS:
    return cheat_catalogue_copy();

  case LIST_PKGS:
    return package_catalogue_copy();

  case LIST_PAYLOADS:
    return payload_catalogue_copy();

  case LIST_PLUGINS:
    return plugin_catalogue_copy();

  case LIST_QUEUE:
    return package_queue_copy();

  default:
    return {};
  }
#endif
#ifdef __PROSPERO__
  std::string blob;

  return ipc_send(LIST, {(int32_t)command}, &blob) ? blob : std::string();
#endif
}

std::string display_dir(std::string dir) {
  if (dir.rfind("/user/", 0) == 0)
    dir.erase(0, 5);

  while (dir.size() > 1 && dir.back() == '/')
    dir.pop_back();

  return dir;
}

std::string parent_dir(const std::string &path) {
  size_t slash = path.find_last_of('/');

  return display_dir(slash == std::string::npos ? std::string()
                                                : path.substr(0, slash));
}

XMLElement *add_row(XMLDocument &doc, XMLElement *list, const char *tag,
                    const std::string &id, const std::string &title,
                    const std::string &second_title, const char *icon) {
  XMLElement *row = doc.NewElement(tag);

  row->SetAttribute("id", id.c_str());
  row->SetAttribute("title", title.c_str());

  if (!second_title.empty())
    row->SetAttribute("second_title", second_title.c_str());

  if (icon)
    set_icon(row, icon);

  list->InsertEndChild(row);

  return row;
}

void add_label(XMLDocument &doc, XMLElement *list, const char *id,
               const std::string &title, bool centered) {
  XMLElement *label = add_row(doc, list, "label", id, title, "", nullptr);

  if (centered)
    label->SetAttribute("style", "center");
}

XMLElement *begin_settings_doc(XMLDocument &doc, const char *id,
                               const std::string &title) {
  doc.InsertFirstChild(doc.NewDeclaration());

  XMLElement *root = doc.NewElement("system_settings");

  root->SetAttribute("version", "1.0");
  root->SetAttribute("plugin", kSettingsPlugin);
  doc.InsertEndChild(root);

  XMLElement *list = doc.NewElement("setting_list");

  list->SetAttribute("id", id);
  list->SetAttribute("title", title.c_str());
  root->InsertEndChild(list);

  return list;
}

std::string print_settings_doc(XMLDocument &doc) {
  XMLPrinter printer;

  doc.Print(&printer);

#ifdef __ORBIS__
  return std::string("\xef\xbb\xbf") + printer.CStr();
#endif
#ifdef __PROSPERO__
  return printer.CStr();
#endif
}

#ifdef __ORBIS__

void append_footer(XMLDocument &doc, XMLElement *list) {
  static constexpr const char *hints[][2] = {
      {"enter", "Enter"}, {"back", "Back"}, {"triangle", "Refresh"}};

  XMLElement *footer = doc.NewElement("footer");

  footer->SetAttribute("id", "_footer");

  for (const auto &hint : hints) {
    XMLElement *entry = doc.NewElement("footer_item");

    entry->SetAttribute("id", hint[0]);
    entry->SetAttribute("title", hint[1]);
    footer->InsertEndChild(entry);
  }

  list->InsertEndChild(footer);
}

std::string decode_hex_id(const std::string &id, const char *prefix) {
  const size_t length = strlen(prefix);

  if (id.compare(0, length, prefix))
    return {};

  std::string encoded = id.substr(length), result;

  if (encoded.empty() || encoded.size() > 2046 || encoded.size() % 2)
    return {};

  auto digit = [](char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                  : -1;
  };

  for (size_t i = 0; i < encoded.size(); i += 2) {
    int a = digit(encoded[i]), b = digit(encoded[i + 1]);

    if (a < 0 || b < 0 || a * 16 + b < 32 || a * 16 + b == 127)
      return {};

    result += char(a * 16 + b);
  }

  return result;
}

#endif

std::string row_id(const char *prefix, const std::string &key, size_t index) {
#ifdef __ORBIS__
  return hex_id(prefix, key);
#endif
#ifdef __PROSPERO__
  return prefix + std::to_string(index + 1);
#endif
}

std::string running_title_id() {
#ifdef __ORBIS__
  XMLDocument doc;
  std::string xml = plugin_catalogue_copy();
  const char *tid = nullptr;

  if (doc.Parse(xml.c_str()) == XML_SUCCESS)
    if (XMLElement *root = doc.FirstChildElement("plugins"))
      tid = root->Attribute("title_id");

  return tid ? tid : "";
#endif
#ifdef __PROSPERO__
  return is_app_running() ? app_tid() : std::string();
#endif
}

bool game_running() {
#ifdef __ORBIS__
  return plugin_target() > 0;
#endif
#ifdef __PROSPERO__
  return is_app_running();
#endif
}

#ifdef __PROSPERO__
std::string doubled_slashes(const std::string &path) {
  std::string doubled;

  for (char c : path) {
    doubled += c;

    if (c == '/')
      doubled += '/';
  }

  return doubled;
}
#endif

std::string icon_path(const char *name) {
#ifdef __ORBIS__
  return std::string("file:///user" ICONS_DIR "icon_") + name + ".png";
#endif
#ifdef __PROSPERO__
  return doubled_slashes(std::string(ICONS_DIR "icon_") + name + ".png");
#endif
}
