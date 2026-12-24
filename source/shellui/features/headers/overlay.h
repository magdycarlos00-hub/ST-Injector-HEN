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
#include "shellui.h"

struct OverlaySettings {
  uint64_t options;
  unsigned colors[SHELLUI_COLOR_COUNT];
  unsigned order;
  unsigned text_size;
};

inline constexpr unsigned overlay_temps_mask =
    SHELLUI_OPTION_CPU | SHELLUI_OPTION_SOC;
inline constexpr unsigned overlay_position_mask =
    SHELLUI_OPTION_RIGHT | SHELLUI_OPTION_BOTTOM | SHELLUI_OPTION_CENTER;
inline constexpr unsigned overlay_ram_mask =
    SHELLUI_OPTION_RAM | SHELLUI_OPTION_RAM_SIZE | SHELLUI_OPTION_RAM_PERCENT;
inline constexpr unsigned overlay_vram_mask = SHELLUI_OPTION_VRAM |
                                              SHELLUI_OPTION_VRAM_SIZE |
                                              SHELLUI_OPTION_VRAM_PERCENT;
inline constexpr unsigned overlay_temps_choices = 4;
inline constexpr unsigned overlay_position_choices = 6;
inline constexpr unsigned overlay_memory_choices = 5;

OverlaySettings overlay_settings();

unsigned overlay_temps_choice(unsigned options);
unsigned overlay_temps_bits(unsigned choice);
unsigned overlay_position_choice(unsigned options);
unsigned overlay_position_bits(unsigned choice);
unsigned overlay_ram_choice(unsigned options);
unsigned overlay_ram_bits(unsigned choice);
unsigned overlay_vram_choice(unsigned options);
unsigned overlay_vram_bits(unsigned choice);

struct OverlayList {
  const char *id;
  unsigned mask;
  unsigned choices;
  unsigned (*choice)(unsigned options);
  unsigned (*bits)(unsigned choice);
};

inline constexpr OverlayList overlay_lists[] = {
    {"id_config_overlay_temps", overlay_temps_mask, overlay_temps_choices,
     overlay_temps_choice, overlay_temps_bits},
    {"id_config_overlay_position", overlay_position_mask,
     overlay_position_choices, overlay_position_choice, overlay_position_bits},
    {"id_config_overlay_ram", overlay_ram_mask, overlay_memory_choices,
     overlay_ram_choice, overlay_ram_bits},
    {"id_config_overlay_vram", overlay_vram_mask, overlay_memory_choices,
     overlay_vram_choice, overlay_vram_bits},
};

inline const OverlayList *overlay_list(const std::string &id) {
  for (const OverlayList &list : overlay_lists)
    if (id == list.id)
      return &list;

  return nullptr;
}

inline constexpr unsigned overlay_row_count = SHELLUI_OVERLAY_ROWS;

const char *overlay_row_title(unsigned row);
bool overlay_row_shown(unsigned row, uint64_t options);
void overlay_order_rows(unsigned code, unsigned rows[overlay_row_count]);
unsigned overlay_order_code(const unsigned rows[overlay_row_count]);

inline constexpr float kScreenWidth = 1920.0f;
inline constexpr float kScreenHeight = 1080.0f;

MonoClass *widget_class();
void set_text(MonoObject *label, const char *text);
std::string net_text(int code);
std::string system_name_text();
MonoObject *scene_root(const char *path);

#ifdef __PROSPERO__
void remove_named(MonoObject *root, const char *name);
#endif

std::string console_ip_address();

void sample_overlay(time_t now);

void update_game_overlay();
bool game_overlay_settling();
void remove_game_overlay();

void update_info_panel(bool wanted);
void remove_info_panel();

#ifdef __PROSPERO__
void *overlay_thread(void *);
#endif
