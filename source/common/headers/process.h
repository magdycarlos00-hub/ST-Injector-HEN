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

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus

#include <string>
#include <vector>

struct process_info {
  int app_id = -1;
  std::string tid;
  std::string name;
  pid_t process_id = -1;
  pid_t parent_id = -1;
  int64_t start_seconds = 0, start_microseconds = 0;
  int64_t born_microseconds = 0;
  std::string thread_name;
  int state = 0;
  uint64_t flags = 0;
  std::string wmesg, lockname;
};

bool same_instance(const process_info &a, const process_info &b);
int64_t process_age_ms(const process_info &info);

std::vector<process_info> proc_list();
std::vector<process_info> proc_list_light();
process_info get_process(pid_t pid);
bool is_stopped(pid_t pid);
bool valid_title_id(const std::string &tid);
std::string proc_name(pid_t pid);
std::string proc_tid(pid_t pid);

process_info front_app();

#ifdef __PROSPERO__

pid_t app_pid();
std::string app_tid();
bool is_app_running();

bool kill_process(const char *name);
#endif

#endif
