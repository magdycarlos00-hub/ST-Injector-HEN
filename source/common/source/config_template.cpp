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
#include "system.h"
#include "system_includes.h"

struct layout_rule {
  const char *section;
  const char *head;
};

static constexpr layout_rule layout_rules[] = {
    {"services", "services."},
    {"overlay", "overlay."},
    {"overlay.colors", "overlay.color."},
    {"overlay.temperatures", "overlay.temps."},
    {"overlay.position", "overlay.position."},
    {"overlay.layout", "overlay."},
    {"general", ""},
    {"general.debug", "debug."},
    {"general.home_screen", "home_screen."},
    {"general.shortcuts", "shortcuts."},
};

std::string config_key(const std::string &section, const std::string &name) {
  for (const layout_rule &rule : layout_rules)
    if (section == rule.section)
      return rule.head + name;

  return section.empty() ? name : section + "." + name;
}

std::string template_text(const char *start, const char *end) {
  const std::string text(start, (size_t)(end - start));
  std::string out;
  size_t at = 0;

  while (at < text.size()) {
    size_t stop = text.find('\n', at);

    if (stop == std::string::npos)
      stop = text.size();

    std::string line = text.substr(at, stop - at);

    at = stop + 1;

    if (line.size() > 4 && line[0] == '@' && line[4] == ' ') {
      if (line.compare(1, 3, PLATFORM_NAME) != 0)
        continue;

      line.erase(0, 5);
    }

    out += line + "\n";
  }

  return out;
}

static std::vector<config_template_line> parse_template() {
  std::vector<config_template_line> parsed;
  const std::string text =
      template_text(_binary_config_ini_start, _binary_config_ini_end);
  std::string section;
  size_t at = 0;

  while (at < text.size()) {
    size_t stop = text.find('\n', at);

    if (stop == std::string::npos)
      stop = text.size();

    std::string line = text.substr(at, stop - at);
    const std::string body = ini_line(line);
    const size_t split = body.find('=');

    at = stop + 1;

    if (!body.empty() && body.front() == '[' && body.back() == ']')
      section = trim_text(body.substr(1, body.size() - 2));

    if (split == std::string::npos || body.front() == '[') {
      parsed.push_back({line, "", ""});
      continue;
    }

    const size_t equals = line.find('=');
    const size_t gap = line.find_first_not_of(' ', equals + 1);

    parsed.push_back(
        {line.substr(0, gap == std::string::npos ? line.size() : gap),
         config_key(section, trim_text(body.substr(0, split))),
         trim_text(body.substr(split + 1))});
  }

  return parsed;
}

const std::vector<config_template_line> &config_template() {
  static std::atomic<const std::vector<config_template_line> *> cached;
  const std::vector<config_template_line> *ready =
      cached.load(std::memory_order_acquire);

  if (ready)
    return *ready;

  auto *built = new std::vector<config_template_line>(parse_template());

  if (cached.compare_exchange_strong(ready, built, std::memory_order_acq_rel))
    return *built;

  delete built;

  return *ready;
}

bool config_default(const std::string &key, std::string &value) {
  for (const config_template_line &line : config_template())
    if (line.key == key) {
      value = line.value;
      return true;
    }

  return false;
}

int config_default_number(const std::string &key) {
  std::string value;

  return config_default(key, value) ? atoi(value.c_str()) : 0;
}
