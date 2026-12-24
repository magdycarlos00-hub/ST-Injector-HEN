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

#include <atomic>
#include <cstdint>
#include <string>

bool start_pkg_server();
void stop_pkg_server();

bool install_pkg(const std::string &target, bool *already_queued = nullptr,
                 std::string *message = nullptr);

std::string pkg_queue_status();

size_t install_pkgs_in(std::string folder, size_t *found = nullptr);

bool pkg_queue_remove(const std::string &target);
size_t pkg_queue_clear();

bool is_pkg_handoff(const std::string &raw);
bool handle_pkg_handoff(int fd, const std::string &raw);

enum class QState { Waiting, Paused, Uploading, Installing, Done, Error };

extern std::atomic_bool stopping;

bool remote_target(const std::string &s);
std::string package_url(const std::string &url);
bool valid_target(const std::string &s);

bool item_exists(int id);
void remove_item(int id);
void set_pct(int id, double pct);
void set_state(int id, QState st, const std::string &msg = "");
void item_requests(int id, bool *cancel, bool *pause);
bool wait_while_paused(int id);

bool run_install(int id, const std::string &target, const std::string &label);

#ifdef __ORBIS__
void stop_pkg_backend();
#endif
