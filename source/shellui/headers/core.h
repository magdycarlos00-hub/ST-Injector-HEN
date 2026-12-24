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

#include "system_includes.h"

#ifdef __ORBIS__

extern char payload_catalogue[131072];

void *shellui_worker(void *argument);
int connection(unsigned short port, unsigned timeout_seconds = 2);
bool transfer_setting(int fd, void *data, size_t size, bool sending);
bool number_ipc(unsigned command, int32_t number, std::string &response,
                int flag = -1);
bool action_ipc(int32_t action, std::string &response, int32_t number = -1,
                const char *text = nullptr);
bool payload_ipc(unsigned command, const char *name, bool automatic,
                 bool enabled, std::string &response, int pid = -1);
void save_settings();
void update_payloads();

#endif

#ifdef __PROSPERO__

bool detour_mono_methods();
void register_thread(pthread_t t);
void kill_threads();
void unload_previous_images();

#endif
