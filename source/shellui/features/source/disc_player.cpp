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
#include "log.h"
#include "sdk_defs.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "overlay.h"
#include "utilities.h"

namespace {
bool eject_disc() {
  MonoClass *utility =
      AppSystem_img
          ? mono_class_from_name(AppSystem_img, appsystem_namespace, "Utility")
          : nullptr;
  int ok = 0;

  invoke_managed(find_method(utility, "EjectDisc", 0), nullptr, nullptr, &ok);

  return ok;
}
}

void run_disc_pass() {
  if (unlink(DISC_PASS_MARKER))
    return;

  const bool close = config_enabled("disc.close_player");
  const bool eject = config_enabled("disc.eject");

  if (!close && !eject)
    return;

  if (!sceLncUtilGetAppId || !sceLncUtilKillApp) {
    hen_log(WARN,
            "[Disc] This firmware has no app lookup, leaving the disc alone");
    return;
  }

  int app = sceLncUtilGetAppId(DISC_PLAYER_TID);

  if (app <= 0)
    return;

  if (close)
    sceLncUtilKillApp((uint32_t)app);

  if (eject && !eject_disc())
    hen_log(WARN, "[Disc] ShellUI would not eject the disc");
}
