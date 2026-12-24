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
#include "system.h"
#include "system_includes.h"

#include <climits>

static std::mutex config_mutex;

static config_map default_map() {
  config_map values;

  for (const config_template_line &line : config_template())
    if (!line.key.empty())
      values[line.key] = line.value;

  return values;
}

static bool write_config_ini(const config_map &values) {
  std::string text;

  for (const config_template_line &line : config_template()) {
    auto found = values.find(line.key);

    text += line.text;

    if (!line.key.empty())
      text += found == values.end() ? line.value : found->second;

    text += "\n";
  }

  if (text.size() >= 16384) {
    errno = EFBIG;
    return false;
  }

  return write_asset(CONFIG_INI, (const uint8_t *)text.data(), text.size());
}

static config_map load_config(bool *unreadable = nullptr) {
  if (!fsize(CONFIG_INI) && (!mkdir(HEN_DIRECTORY, 0777) || errno == EEXIST))
    write_config_ini(default_map());

  config_map values = default_map();
  FILE *file = fopen(CONFIG_INI, "r");

  if (unreadable)
    *unreadable = !file && fsize(CONFIG_INI) > 0;

  if (!file)
    return values;

  char line[512];
  std::string section;

  while (fgets(line, sizeof(line), file)) {
    const std::string text = ini_line(line);

    if (text.empty())
      continue;

    if (text.front() == '[' && text.back() == ']') {
      section = trim_text(text.substr(1, text.size() - 2));
      continue;
    }

    const size_t split = text.find('=');
    const std::string key = trim_text(text.substr(0, split));

    if (split != std::string::npos && !key.empty())
      values[config_key(section, key)] = trim_text(text.substr(split + 1));
  }

  fclose(file);

  return values;
}

config_map read_config() {
  std::lock_guard<std::mutex> guard(config_mutex);

  return load_config();
}

bool config_flag(const config_map &values, const std::string &key) {
  auto found = values.find(key);

  return found != values.end() &&
         (found->second == "true" || found->second == "1" ||
          found->second == "on");
}

int config_number(const config_map &values, const std::string &key,
                  int fallback) {
  auto found = values.find(key);

  if (found == values.end() || found->second.empty())
    return fallback;

  char *stop = nullptr;
  long parsed = strtol(found->second.c_str(), &stop, 10);

  if (stop == found->second.c_str() || parsed < INT_MIN || parsed > INT_MAX)
    return fallback;

  return (int)parsed;
}

bool config_enabled(const std::string &key) {
  return config_flag(read_config(), key);
}

int config_integer(const std::string &key, int fallback) {
  return config_number(read_config(), key, fallback);
}

bool set_config_bool(const std::string &key, int override_flag, bool &saved) {
  std::lock_guard<std::mutex> guard(config_mutex);
  bool unreadable = false;
  config_map values = load_config(&unreadable);
  bool current = config_flag(values, key);

  if (unreadable) {
    hen_log(ERROR,
            "[Config] Not saving %s: " CONFIG_INI
            " exists but cannot be opened",
            key.c_str());
    saved = current;
    return false;
  }

  saved = override_flag < 0 ? !current : override_flag != 0;
  values[key] = saved ? "true" : "false";

  return write_config_ini(values);
}

bool toggle_config(const std::string &key, int override_flag) {
  bool saved = false;

  return set_config_bool(key, override_flag, saved) && saved;
}

bool set_config_int(const std::string &key, int value) {
  std::lock_guard<std::mutex> guard(config_mutex);
  bool unreadable = false;
  config_map values = load_config(&unreadable);

  if (unreadable) {
    hen_log(ERROR,
            "[Config] Not saving %s=%d: " CONFIG_INI
            " exists but cannot be opened",
            key.c_str(), value);
    return false;
  }

  values[key] = std::to_string(value);

  return write_config_ini(values);
}

#ifdef __ORBIS__

bool init_services() {
  std::lock_guard<std::mutex> guard(config_mutex);

  load_config();

  return fsize(CONFIG_INI) > 0;
}

#endif
