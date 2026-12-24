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

#include "config.h"
#include "daemon.h"
#include "globals.h"
#include "log.h"
#include "payload.h"
#include "process.h"
#include "system.h"
#include "system_includes.h"
#include "xml.h"
#include <deque>
#include <memory>
#include <set>

namespace plugin_detail {

bool settle_game(const process_info &game);

inline process_info refreshed(const process_info &game) {
  process_info process = get_process(game.process_id);

  if (same_instance(process, game))
    return process;

  return {};
}

inline bool game_ready(const process_info &game) {
  static constexpr uint64_t busy =
      P_PPWAIT | P_WEXIT | P_WKILLED | P_INEXEC | P_TRACED | P_STOPPED;

  return game.process_id > 0 && (game.state == SRUN || game.state == SSLEEP) &&
         !(game.flags & busy);
}

}
