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
#include "log.h"
#include "payload.h"
#include "payload_internal.h"
#include "process.h"
#include "system.h"
#include "system_includes.h"

using namespace payload_detail;

namespace {

void add_rule(std::vector<plugin_binding> &all, const std::string &path,
              const std::string &title, bool autoload) {
  plugin_binding *slot = nullptr;

  for (plugin_binding &known : all) {
    if (known.path == path) {
      slot = &known;
      break;
    }
  }

  if (!slot) {
    all.push_back({path, {}});
    slot = &all.back();
  }

  for (plugin_rule &rule : slot->rules) {
    if (rule.title == title) {
      rule.autoload = rule.autoload || autoload;
      return;
    }
  }

  slot->rules.push_back({title, autoload});
}

void write_group(std::string &text, const plugin_binding &binding,
                 bool autoload) {
  bool any = false;

  for (const plugin_rule &rule : binding.rules) {
    if (rule.autoload != autoload)
      continue;

    text += "[" + rule.title + "]\n";
    any = true;
  }

  if (any)
    text += binding.path + (autoload ? "?autoload\n\n" : "\n\n");
}

}

void init_plugins_ini() {
  FILE *f = path_exists(PLUGINS_INI) ? nullptr : fopen(PLUGINS_INI, "w");

  if (f) {
    const std::string header =
        template_text(_binary_plugins_ini_start, _binary_plugins_ini_end);

    fwrite(header.data(), 1, header.size(), f);
    fclose(f);
  }
}

std::vector<plugin_binding> plugin_bindings() {
  std::vector<plugin_binding> all;

  init_plugins_ini();

  const std::string text = read_text_file(PLUGINS_INI);
  std::vector<std::string> sections;
  bool sections_used = false;
  size_t start = 0;

  while (start < text.size()) {
    size_t end = text.find('\n', start);

    if (end == std::string::npos)
      end = text.size();

    std::string line = text.substr(start, end - start);
    char *s = line.data();

    start = end + 1;

    if ((unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB &&
        (unsigned char)s[2] == 0xBF)
      s += 3;

    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
      ++s;

    if (!*s || *s == ';' || *s == '#')
      continue;

    if (*s == '[') {
      char *close = strchr(s, ']');

      if (!close)
        continue;

      if (sections_used) {
        sections.clear();
        sections_used = false;
      }

      sections.push_back(upper_text(std::string(s + 1, close - s - 1)));
      continue;
    }

    char *comment = strpbrk(s, ";#");

    if (comment)
      *comment = '\0';

    std::string path = s;

    while (!path.empty() && (path.back() == ' ' || path.back() == '\t' ||
                             path.back() == '\r' || path.back() == '\n'))
      path.pop_back();

    if (path.empty())
      continue;

    bool autoload = false;
    size_t query = path.find('?');

    if (query != std::string::npos) {
      autoload = autoload_option(path.substr(query + 1));
      path.erase(query);
    }

    if (path.empty())
      continue;

    if (sections.empty())
      add_rule(all, path, kPluginEveryTitle, autoload);

    for (const std::string &section : sections)
      add_rule(all, path, section, autoload);

    sections_used = true;
  }

  return all;
}

const plugin_binding *plugin_for(const std::vector<plugin_binding> &all,
                                 const std::string &filename) {
  for (const plugin_binding &binding : all)
    if (base_name(binding.path) == filename)
      return &binding;

  return nullptr;
}

bool plugin_allows(const plugin_binding *binding, const std::string &tid) {
  if (!binding)
    return true;

  bool restricted = false;

  for (const plugin_rule &rule : binding->rules) {
    if (rule.title == kPluginEveryTitle || rule.title == tid)
      return true;

    if (!rule.autoload)
      restricted = true;
  }

  return !restricted;
}

bool plugin_auto(const plugin_binding *binding, const std::string &tid) {
  if (!binding)
    return false;

  for (const plugin_rule &rule : binding->rules)
    if (rule.autoload && (rule.title == kPluginEveryTitle || rule.title == tid))
      return true;

  return false;
}

std::vector<std::string> plugin_auto_titles(const plugin_binding *binding) {
  std::vector<std::string> titles;

  if (binding)
    for (const plugin_rule &rule : binding->rules)
      if (rule.autoload)
        titles.push_back(rule.title);

  return titles;
}

std::string plugin_titles(const plugin_binding *binding) {
  std::string out;

  if (!binding)
    return out;

  for (const plugin_rule &rule : binding->rules) {
    if (rule.title == kPluginEveryTitle)
      return "any title";

    if (!out.empty())
      out += ", ";

    out += rule.title;
  }

  return out;
}

std::string plugin_auto_text(const plugin_binding *binding) {
  std::string out;

  for (const std::string &title : plugin_auto_titles(binding)) {
    if (title == kPluginEveryTitle)
      return "every title";

    if (!out.empty())
      out += ", ";

    out += title;
  }

  return out;
}

bool set_plugin_auto(const std::string &filename, const std::string &title,
                     bool enabled, const std::string &path) {
  const std::string scope = upper_text(title);

  if (filename.empty() || filename.find('/') != std::string::npos ||
      filename.find_first_of("?;#[]\r\n") != std::string::npos)
    return false;

  if (scope != kPluginEveryTitle && !valid_title_id(scope))
    return false;

  std::vector<plugin_binding> all = plugin_bindings();
  plugin_binding *slot = nullptr;

  for (plugin_binding &binding : all) {
    if (base_name(binding.path) == filename) {
      slot = &binding;
      break;
    }
  }

  if (enabled && path.empty())
    return false;

  if (!slot) {
    if (!enabled)
      return true;

    all.push_back({path, {}});
    slot = &all.back();
  } else if (enabled) {
    slot->path = path;
  }

  auto rule = std::find_if(
      slot->rules.begin(), slot->rules.end(),
      [&](const plugin_rule &known) { return known.title == scope; });

  if (enabled) {
    if (rule != slot->rules.end())
      rule->autoload = true;
    else
      slot->rules.push_back({scope, true});
  } else if (rule != slot->rules.end() && rule->autoload) {
    slot->rules.erase(rule);
  } else {
    return true;
  }

  std::string text =
      template_text(_binary_plugins_ini_start, _binary_plugins_ini_end);

  for (const plugin_binding &binding : all) {
    write_group(text, binding, false);
    write_group(text, binding, true);
  }

  const std::string temporary = std::string(PLUGINS_INI) + ".tmp";

  FILE *f = fopen(temporary.c_str(), "w");

  if (!f)
    return false;

  bool written = fwrite(text.data(), 1, text.size(), f) == text.size();

  written = fclose(f) == 0 && written;

  if (written && rename(temporary.c_str(), PLUGINS_INI) == 0)
    return true;

  remove(temporary.c_str());

  return false;
}
