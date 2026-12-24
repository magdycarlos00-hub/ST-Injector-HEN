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

#pragma once

#include <map>
#include <string>
#include <vector>

using config_map = std::map<std::string, std::string>;

extern "C" const char _binary_config_ini_start[], _binary_config_ini_end[];
extern "C" const char _binary_payloads_ini_start[], _binary_payloads_ini_end[];
extern "C" const char _binary_plugins_ini_start[], _binary_plugins_ini_end[];

struct config_template_line {
  std::string text;
  std::string key;
  std::string value;
};

std::string template_text(const char *start, const char *end);
std::string config_key(const std::string &section, const std::string &name);
const std::vector<config_template_line> &config_template();

bool config_default(const std::string &key, std::string &value);
int config_default_number(const std::string &key);

config_map read_config();
bool config_flag(const config_map &values, const std::string &key);
int config_number(const config_map &values, const std::string &key,
                  int fallback);
bool config_enabled(const std::string &key);
int config_integer(const std::string &key, int fallback = 0);
bool toggle_config(const std::string &key, int override_flag = -1);

bool set_config_bool(const std::string &key, int override_flag, bool &saved);
bool set_config_int(const std::string &key, int value);

#ifdef __ORBIS__
bool init_services();
#endif
