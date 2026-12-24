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
#include "payload.h"
#include "system_includes.h"
#include "xml.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "toolbox_internal.h"

#ifdef __PROSPERO__
std::vector<xml_file_ident> xml_files;
#endif

namespace {
std::string payload_title(const std::string &name, bool running, int pid) {
  return running && pid > 0 ? name + " · PID " + std::to_string(pid) : name;
}

struct PayloadFile {
  std::string name;
  std::string path;
  bool running;
  bool autoload;
  int pid;
};

bool read_payload_list(std::vector<PayloadFile> &files) {
  XMLDocument catalogue;
  const std::string xml = daemon_list(LIST_PAYLOADS);

  catalogue.Parse(xml.c_str());

  XMLElement *root = catalogue.FirstChildElement("payloads");

  for (XMLElement *entry = root ? root->FirstChildElement("payload") : nullptr;
       entry; entry = entry->NextSiblingElement("payload")) {
    const char *name = entry->Attribute("name");
    const char *path = entry->Attribute("path");

    if (!name || !*name || strlen(name) > 255 || strchr(name, '/'))
      continue;

    files.push_back({name, path ? path : std::string(PAYLOAD_DIR) + name,
                     entry->BoolAttribute("running"),
                     entry->BoolAttribute("autoload"),
                     entry->IntAttribute("pid", 0)});
  }

  return root != nullptr;
}
}

bool payload_manager_path(const std::string &path) {
  return path.starts_with(PAYLOAD_MANAGER_DIR);
}

bool has_manager_payloads() {
  std::vector<PayloadFile> files;

  read_payload_list(files);

  for (const PayloadFile &file : files)
    if (payload_manager_path(file.path))
      return true;

  return false;
}

void append_payloads(XMLDocument &doc, XMLElement *list, bool automatic,
                     bool manager) {
#ifdef __PROSPERO__
  xml_files.clear();
#endif

  std::vector<PayloadFile> files;
  bool known = read_payload_list(files);
  size_t count = 0;

  for (const PayloadFile &file : files) {
    if (count >= kMaxRows)
      break;

    if (!automatic && payload_manager_path(file.path) != manager)
      continue;

    const std::string id = row_id(
        automatic ? kAutoPayloadPrefix : kPayloadPrefix, file.name, count);
    std::string second_title =
        automatic       ? "Load this payload whenever " NAME_SYM " starts"
        : file.autoload ? "Loads automatically with " NAME_SYM
                        : "Start or stop this payload";
    const std::string folder = parent_dir(file.path);

    if (folder != display_dir(PAYLOAD_DIR))
      second_title += " · " + folder;

    bool enabled = false;

#ifdef __ORBIS__
    enabled = automatic ? file.autoload : file.running;
    payload_toggle_value(id, enabled);
#endif

    add_row(doc, list, "toggle_switch", id,
            automatic ? file.name
                      : payload_title(file.name, file.running, file.pid),
            second_title, automatic ? "autoload" : "payloads")
        ->SetAttribute("value", enabled ? "1" : "0");

#ifdef __PROSPERO__
    xml_files.push_back(
        {false, id, file.name, parent_dir(file.path), file.path, automatic});
#endif

    count++;
  }

  if (!count)
    add_label(doc, list,
              automatic ? "id_no_auto_payloads_label" : "id_no_payloads_label",
              !known ? std::string("Payload list loading; reopen Toolbox")
              : manager
                  ? "No payloads found in " + display_dir(PAYLOAD_MANAGER_DIR)
                  : "No payloads found in " + display_dir(PAYLOAD_DIR) +
                        ", /data/payloads or payloads on a drive");
}

#ifdef __ORBIS__

bool payload_toggle_value(const std::string &id, bool &enabled) {
  if (cheat_toggle_value(id, enabled))
    return true;

  bool rule = id.compare(0, strlen(kAutoPluginPrefix), kAutoPluginPrefix) == 0;
  bool plugin =
      rule || id.compare(0, strlen(kPluginPrefix), kPluginPrefix) == 0;
  bool automatic = rule || id.compare(0, strlen(kAutoPayloadPrefix),
                                      kAutoPayloadPrefix) == 0;
  const std::string prefix = rule        ? kAutoPluginPrefix
                             : plugin    ? kPluginPrefix
                             : automatic ? kAutoPayloadPrefix
                                         : kPayloadPrefix;

  if (id.compare(0, prefix.size(), prefix))
    return false;

  std::string name;
  const std::string encoded = id.substr(prefix.size());

  if (encoded.empty() || encoded.size() > 510 || encoded.size() % 2)
    return false;

  for (size_t i = 0; i < encoded.size(); i += 2) {
    auto digit = [](char c) {
      return c >= '0' && c <= '9'   ? c - '0'
             : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                    : -1;
    };

    int a = digit(encoded[i]), b = digit(encoded[i + 1]);

    if (a < 0 || b < 0 || !(a * 16 + b) || a * 16 + b == '/')
      return false;

    name += static_cast<char>(a * 16 + b);
  }

  if (pending_payload_value(name.c_str(), automatic, enabled, plugin))
    return true;

  XMLDocument catalogue;
  std::string xml = plugin ? plugin_catalogue_copy() : payload_catalogue_copy();

  if (catalogue.Parse(xml.c_str()) != XML_SUCCESS)
    return false;

  XMLElement *root =
      catalogue.FirstChildElement(plugin ? "plugins" : "payloads");

  std::string scope;

  if (rule) {
    size_t bar = name.find('|');

    if (bar == std::string::npos)
      return false;

    scope = name.substr(0, bar);
    name.erase(0, bar + 1);
  }

  for (XMLElement *entry =
           root ? root->FirstChildElement(plugin ? "plugin" : "payload")
                : nullptr;
       entry;
       entry = entry->NextSiblingElement(plugin ? "plugin" : "payload")) {
    const char *file = entry->Attribute("name");

    if (rule && file && name == file) {
      const std::vector<std::string> titles =
          split_titles(entry->Attribute("auto_titles"));

      enabled =
          scope == kPluginEveryTitle
              ? entry->BoolAttribute("auto_all")
              : std::find(titles.begin(), titles.end(), scope) != titles.end();
      return true;
    }

    if (file && name == file) {
      enabled = entry->BoolAttribute(plugin      ? "loaded"
                                     : automatic ? "autoload"
                                                 : "running");
      return true;
    }
  }

  return false;
}

bool payload_row_key(const std::string &id, std::string &prefix,
                     std::string &key) {
  const size_t length = strlen(kAutoPayloadPrefix);

  if (id.size() <= length || id.compare(0, length, kAutoPayloadPrefix))
    return false;

  prefix = kAutoPayloadPrefix;
  key = id.substr(length);

  return true;
}

bool payload_row_title(const std::string &id, std::string &title) {
  const std::string name = decode_hex_id(id, kPayloadPrefix);

  if (name.empty())
    return false;

  std::vector<PayloadFile> files;

  read_payload_list(files);

  for (const PayloadFile &file : files) {
    if (file.name != name)
      continue;

    title = payload_title(file.name, file.running, file.pid);
    return true;
  }

  return false;
}

#endif
