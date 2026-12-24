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
#include "ipc.h"
#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "nav_patch.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "ui.h"
#include "utilities.h"

namespace {
constexpr const char *kBoardId = "id_qr_board";

struct QrCode {
  const char *file;
  const char *title;
  float source;
};

constexpr QrCode qr_codes[] = {
    {"qr_donate.png", "Send a donation", 125.0f},
    {"qr_issues.png", "Report an issue", 125.0f},
    {"qr_discord.png", "Join the Discord", 125.0f},
};

constexpr unsigned qr_count = sizeof(qr_codes) / sizeof(qr_codes[0]);
constexpr float kCenterFirst = 480.0f;
constexpr float kCenterStep = 480.0f;

#ifdef __ORBIS__
#define QR_URI_PREFIX "file:///user"

constexpr float kScale = 2.0f;
constexpr float kCodeY = 195.0f;
constexpr float kTitleY = 150.0f;
constexpr float kTitleSize = 28.0f;
constexpr float kTitleWidth = 360.0f;
#endif
#ifdef __PROSPERO__
#define QR_URI_PREFIX ""

constexpr float kScale = 2.4f;
constexpr float kCodeY = 230.0f;
constexpr float kTitleY = 176.0f;
constexpr float kTitleSize = 34.0f;
constexpr float kTitleWidth = 440.0f;
#endif
}

bool is_qr_row(const std::string &id) { return id == kBoardId; }

bool create_qr_row(MonoObject *, const std::string &) { return true; }

void sync_qr_page(MonoObject *, const std::string &) {}
