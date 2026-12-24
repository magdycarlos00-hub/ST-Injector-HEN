/*
Copyright (C) 2025 etaHEN / LightningMods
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

#ifdef __PROSPERO__

struct MonoImage;
struct MonoObject;

#define HOMEUI_TITLE_ID "NPXS40002"
#define CONTROL_CENTER_TITLE_ID "NPXS40003"
#define LIBRARY_TITLE_ID "NPXS40071"

#define HOMEUI_NAV_URI_PREFIX NAME "?Toolbox="
#define HOMEUI_NAV_URI HOMEUI_NAV_URI_PREFIX "1"

#define HOMEUI_NAV_TITLE NAME_SYM " Toolbox"

#define QUICK_MENU_ID "nexhen"
#define QUICK_MENU_SLOT_KEY "home_screen.quick_menu_slot"
#define QUICK_MENU_SLOT_MARK "[nexHEN] quick menu slot "
#define QUICK_MENU_SLOTS 16

bool patch_toolbox_shortcuts(unsigned char *buffer, int size);

bool is_homeui_nav_uri(const std::string &uri);
std::string homeui_nav_page(const std::string &uri);
bool is_homeui_nav_icon(MonoObject *source);

bool resolve_app_reload(MonoImage *react_common);
void queue_app_reload(const char *title_id);
void run_pending_app_reloads();

#endif
