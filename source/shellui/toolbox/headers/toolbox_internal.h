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

#include "globals.h"
#include "shellui.h"
#include "system_includes.h"
#include "xml.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"

struct ToolboxItem {
  const char *parent;
  const char *id;
  const char *title;
  const char *type;
  const char *detail;
  const char *icon;
};

#ifdef __ORBIS__
inline constexpr const char *kDebugSettingsFile =
    "DebugSettings/data/debug_settings.xml";
#define SHARE_BUTTON "Share"
#endif

#ifdef __PROSPERO__
inline constexpr const char *kDebugSettingsFile = "stock_debug_settings.xml";
#define SHARE_BUTTON "Create"
#endif

inline constexpr size_t kMaxRows = 64;

inline constexpr ToolboxItem toolbox_items[] = {
    {"", "id_pkg_installer", "Package Installer", "setting_list",
     "From /data/" NAME "/pkgs, /data/pkgs or pkgs on a drive", "package"},
    {"id_pkg_installer", "id_pkg_queue", "Installation Queue", "setting_list",
     "Waiting, installing and completed packages", "queue"},
    {"", "id_payloads", "Payloads", "setting_list",
     "Start payloads and choose what loads with " NAME_SYM, "payloads"},
    {"id_payloads", "id_payload_list", "Installed Payloads", "setting_list",
     "From /data/" NAME
     "/payloads or plugins, /data/payloads or payloads on a drive",
     "folder"},
    {"id_payloads", "id_manager_payloads", "Payload Manager", "setting_list",
     "From /data/pldmgr/payloads", "folder"},
    {"id_payloads", "id_auto_payloads", "Load at Startup", "setting_list",
     "Choose automatic payloads", "autoload"},
    {"", "id_plugins", "Plugins", "setting_list",
     "Load plugins into the running game", "plugins"},
    {"", "id_cheats", "Cheats", "setting_list",
     "Cheats for the running game and cheat downloads", "cheats"},
    {"id_cheats", "id_config_cheats_source", "Cheat Source", "list",
     "Where cheat downloads come from", nullptr},
    {"id_config_cheats_source", "id_config_cheats_source_etahen", "etaHEN",
     "list_item", "", nullptr},
    {"id_config_cheats_source", "id_config_cheats_source_goldhen", "GoldHEN",
     "list_item", "", nullptr},
    {"id_config_cheats_source", "id_config_cheats_source_onionhen", "OnionHEN",
     "list_item", "", nullptr},
    {"id_cheats", "id_dl_cheats", "Download Cheats", "button",
     "Gets the latest cheats for the running game", "download"},
    {"id_cheats", "id_dl_all_cheats", "Download All Cheats", "button",
     "Gets every cheat there is; no game needs to be running", "download_all"},
    {"", "id_config", "Configuration", "setting_list",
     "Services, game overlay and system", "settings"},
    {"id_config", "id_services", "Services", "setting_list",
     "Servers that start with " NAME_SYM, "services"},
#ifdef __ORBIS__
    {"id_services", "id_config_services_binsrv", "BIN Loader", "toggle_switch",
     "binldr · port 9090", nullptr},
#endif
    {"id_services", "id_config_services_elfldr", "ELF Loader", "toggle_switch",
     "elfldr · port 9021", nullptr},
    {"id_services", "id_config_services_ftpsrv", "FTP Server", "toggle_switch",
     "ftpsrv · port 2121", nullptr},
    {"id_services", "id_config_services_klogsrv", "Kernel Log Server",
     "toggle_switch", "klogsrv · port 3232", nullptr},
    {"id_services", "id_config_services_websrv", "Web Server", "toggle_switch",
     "websrv · port 8080", nullptr},
    {"id_services", "id_config_services_shsrv", "Shell Server", "toggle_switch",
     "shsrv · port 2323", nullptr},
    {"id_services", "id_config_services_gdbsrv", "Debug Server",
     "toggle_switch", "gdbsrv · port 2159", nullptr},
    {"id_services", "id_config_services_rpcsrv", "Discord RPC Server",
     "toggle_switch", "rpcsrv · port 8000", nullptr},
    {"id_config", "id_config_overlay", "Game Overlay", "setting_list",
     "Performance stats drawn over games", "overlay"},
    {"id_config_overlay", "id_config_overlay_enable", "Show Overlay",
     "toggle_switch", "Turns the whole overlay on or off", nullptr},
    {"id_config_overlay", "id_config_overlay_position", "Position", "list",
     "Screen corner the overlay sits in", nullptr},
    {"id_config_overlay_position", "id_config_overlay_pos_tl", "Top Left",
     "list_item", "", nullptr},
    {"id_config_overlay_position", "id_config_overlay_pos_tr", "Top Right",
     "list_item", "", nullptr},
    {"id_config_overlay_position", "id_config_overlay_pos_bl", "Bottom Left",
     "list_item", "", nullptr},
    {"id_config_overlay_position", "id_config_overlay_pos_br", "Bottom Right",
     "list_item", "", nullptr},
    {"id_config_overlay_position", "id_config_overlay_pos_tc", "Top Center",
     "list_item", "", nullptr},
    {"id_config_overlay_position", "id_config_overlay_pos_bc", "Bottom Center",
     "list_item", "", nullptr},
    {"id_config_overlay", "id_config_overlay_colors", "Colors", "setting_list",
     "Red, green and blue for the overlay", "colors"},
    {"id_config_overlay_colors", "id_color_label_r", "Label Red", "button",
     "Red channel of the captions", "channel"},
    {"id_config_overlay_colors", "id_color_label_g", "Label Green", "button",
     "Green channel of the captions", "channel"},
    {"id_config_overlay_colors", "id_color_label_b", "Label Blue", "button",
     "Blue channel of the captions", "channel"},
    {"id_config_overlay_colors", "id_color_value_r", "Value Red", "button",
     "Red channel of the readings", "channel"},
    {"id_config_overlay_colors", "id_color_value_g", "Value Green", "button",
     "Green channel of the readings", "channel"},
    {"id_config_overlay_colors", "id_color_value_b", "Value Blue", "button",
     "Blue channel of the readings", "channel"},
    {"id_config_overlay_colors", "id_color_bg_r", "Background Red", "button",
     "Red channel of the panel behind the overlay", "channel"},
    {"id_config_overlay_colors", "id_color_bg_g", "Background Green", "button",
     "Green channel of the panel behind the overlay", "channel"},
    {"id_config_overlay_colors", "id_color_bg_b", "Background Blue", "button",
     "Blue channel of the panel behind the overlay", "channel"},
    {"id_config_overlay_colors", "id_color_bg_a", "Background Opacity",
     "button", "How solid the panel behind the overlay is", "opacity"},
    {"id_config_overlay", "id_config_overlay_text_size", "Text Size", "list",
     "How large the overlay text is", nullptr},
    {"id_config_overlay_text_size", "id_config_overlay_text_size_small",
     "Small", "list_item", "", nullptr},
    {"id_config_overlay_text_size", "id_config_overlay_text_size_medium",
     "Medium", "list_item", "", nullptr},
    {"id_config_overlay_text_size", "id_config_overlay_text_size_large",
     "Large", "list_item", "", nullptr},
    {"id_config_overlay", "id_overlay_order", "Display Order", "link",
     "Choose which stats come first", nullptr},
    {"id_config_overlay", "id_config_overlay_fps", "FPS", "toggle_switch",
     "Frame rate of the running game", nullptr},
    {"id_config_overlay", "id_config_overlay_frame_time", "Frame Time",
     "toggle_switch", "How long each frame takes, in milliseconds", nullptr},
    {"id_config_overlay", "id_config_overlay_fps_min", "Lowest FPS",
     "toggle_switch", "The lowest frame rate since the game opened", nullptr},
    {"id_config_overlay", "id_config_overlay_fps_average", "Average FPS",
     "toggle_switch", "The average frame rate since the game opened", nullptr},
    {"id_config_overlay", "id_config_overlay_runtime", "Play Time",
     "toggle_switch", "How long the running game has been open", nullptr},
    {"id_config_overlay", "id_config_overlay_uptime", "Console Uptime",
     "toggle_switch", "How long the console has been on", nullptr},
    {"id_config_overlay", "id_config_overlay_cpu_freq", "CPU Frequency",
     "toggle_switch", "Current CPU clock speed", nullptr},
    {"id_config_overlay", "id_config_overlay_cpu_average", "CPU Usage",
     "toggle_switch", "How busy the CPU is, averaged across all cores",
     nullptr},
    {"id_config_overlay", "id_config_overlay_threads", "Thread Count",
     "toggle_switch", "Threads running on the console", nullptr},
    {"id_config_overlay", "id_config_overlay_ram", "RAM Usage", "list",
     "System memory in use", nullptr},
    {"id_config_overlay_ram", "id_config_overlay_ram_off", "Off", "list_item",
     "", nullptr},
    {"id_config_overlay_ram", "id_config_overlay_ram_plain", "Used / Total",
     "list_item", "", nullptr},
    {"id_config_overlay_ram", "id_config_overlay_ram_full", "Used / Total (%)",
     "list_item", "", nullptr},
    {"id_config_overlay_ram", "id_config_overlay_ram_share", "Percentage",
     "list_item", "", nullptr},
    {"id_config_overlay_ram", "id_config_overlay_ram_used", "Used", "list_item",
     "", nullptr},
    {"id_config_overlay", "id_config_overlay_vram", "VRAM Usage", "list",
     "Video memory in use", nullptr},
    {"id_config_overlay_vram", "id_config_overlay_vram_off", "Off", "list_item",
     "", nullptr},
    {"id_config_overlay_vram", "id_config_overlay_vram_plain", "Used / Total",
     "list_item", "", nullptr},
    {"id_config_overlay_vram", "id_config_overlay_vram_full",
     "Used / Total (%)", "list_item", "", nullptr},
    {"id_config_overlay_vram", "id_config_overlay_vram_share", "Percentage",
     "list_item", "", nullptr},
    {"id_config_overlay_vram", "id_config_overlay_vram_used", "Used",
     "list_item", "", nullptr},
    {"id_config_overlay", "id_config_overlay_ip", "IP Address", "toggle_switch",
     "Network address of this console", nullptr},
    {"id_config_overlay", "id_config_overlay_fan", "Fan Speed", "toggle_switch",
     "Current cooling fan duty cycle", nullptr},
    {"id_config_overlay", "id_config_overlay_background", "Background",
     "toggle_switch", "Draws a translucent panel behind the overlay", nullptr},
    {"id_config_overlay", "id_config_overlay_temps", "Temperatures", "list",
     "CPU, SoC or both", nullptr},
    {"id_config_overlay_temps", "id_config_overlay_temps_none", "None",
     "list_item", "", nullptr},
    {"id_config_overlay_temps", "id_config_overlay_temps_cpu", "CPU",
     "list_item", "", nullptr},
    {"id_config_overlay_temps", "id_config_overlay_temps_soc", "SoC",
     "list_item", "", nullptr},
    {"id_config_overlay_temps", "id_config_overlay_temps_all", "Both",
     "list_item", "", nullptr},
    {"id_config_overlay", "id_config_overlay_fahrenheit", "Use Fahrenheit",
     "toggle_switch", "Shows temperatures in °F", nullptr},
    {"id_config", "id_system", "System", "setting_list",
     "Fan, drives, disc and home screen", "system"},
    {"id_system", "id_config_fan_target", "Fan Target", "button",
     "Temperature the fan works to hold", "thermometer"},
    {"id_system", "id_config_fan_reset", "Reset Fan Target", "button",
     "Restores the stock temperature target", "reset"},
    {"id_system", "id_config_home_screen_dev_panel", "Console Info Overlay",
     "toggle_switch", "Shows console information on the home screen", "panel"},
    {"id_system", "id_config_mounts_external", "Mount USB and External Drives",
     "toggle_switch", "Makes connected drives available to apps", "usb"},
    {"id_system", "id_config_home_screen_show_title_ids",
     "Show Title IDs on Home Screen", "toggle_switch",
     "Shows the title ID on each game tile", "title_ids"},
#ifdef __ORBIS__
    {"id_system", "id_config_home_screen_hide_psn_tiles",
     "Hide PSN Tiles on Home Screen", "toggle_switch",
     "Hides What's New, PlayStation Store, Live from PlayStation and other PSN "
     "items",
     "title_ids"},
#endif
    {"id_system", "id_config_disc_close_player", "Close Disc Player on Load",
     "toggle_switch", "Closes the disc player once " NAME " has loaded from it",
     "disc"},
    {"id_system", "id_config_disc_eject", "Eject Disc on Load", "toggle_switch",
     "Ejects the disc " NAME " was loaded from", "eject"},
    {"id_system", "id_remote_play", "Remote Play", "button",
     "Pair a phone, PC or handheld with this console", "remote_play"},
    {"id_system", "id_config_debug_menu", "Debug Menu", "list",
     "How much of the console's own debug menu is offered", nullptr},
    {"id_config_debug_menu", "id_config_debug_menu_off", "Off", "list_item", "",
     nullptr},
    {"id_config_debug_menu", "id_config_debug_menu_mini", "Mini Menu",
     "list_item", "", nullptr},
    {"id_config_debug_menu", "id_config_debug_menu_full", "Full Menu",
     "list_item", "", nullptr},
    {"id_config", "id_datetime", "Date and Time", "setting_list",
     "Set the clock from the network or to a fixed date", "clock"},
    {"id_datetime", "id_datetime_update", "Update Date and Time", "button",
     "Sets the console clock now from the chosen source", nullptr},
    {"id_datetime", "id_config_datetime_source", "Update Source", "list",
     "Where the date and time come from", nullptr},
    {"id_config_datetime_source", "id_config_datetime_source_net",
     "Network (time1.google.com)", "list_item", "", nullptr},
    {"id_config_datetime_source", "id_config_datetime_source_fake",
     "Fake Date (" SHELLUI_CLOCK_FAKE_TEXT ")", "list_item", "", nullptr},
    {"id_datetime", "id_config_datetime_auto", "Update at Startup", "list",
     "Sets the clock every time " NAME " loads", nullptr},
    {"id_config_datetime_auto", "id_config_datetime_auto_off", "Off",
     "list_item", "", nullptr},
    {"id_config_datetime_auto", "id_config_datetime_auto_on", "On", "list_item",
     "", nullptr},
    {"id_config", "id_shortcuts", "Controller Shortcuts", "setting_list",
     "Open the toolbox or cheats from anywhere", "buttons"},
    {"id_shortcuts", "id_config_shortcuts_toolbox", "Open Toolbox", "list",
     "Opens the toolbox, even while a game is running", nullptr},
    {"id_config_shortcuts_toolbox", "id_config_shortcuts_toolbox_off", "Off",
     "list_item", "", nullptr},
    {"id_config_shortcuts_toolbox", "id_config_shortcuts_toolbox_hold",
     "Hold " SHARE_BUTTON, "list_item", "", nullptr},
    {"id_config_shortcuts_toolbox", "id_config_shortcuts_toolbox_tap",
     "Tap " SHARE_BUTTON, "list_item", "", nullptr},
#ifdef __ORBIS__
    {"id_config_shortcuts_toolbox", "id_config_shortcuts_toolbox_double",
     "Double-tap " SHARE_BUTTON, "list_item", "", nullptr},
    {"id_config_shortcuts_toolbox", "id_config_shortcuts_toolbox_ps",
     "Double-press PS", "list_item", "", nullptr},
#endif
    {"id_shortcuts", "id_config_shortcuts_cheats", "Open Cheats", "list",
     "Opens cheats for the running game", nullptr},
    {"id_config_shortcuts_cheats", "id_config_shortcuts_cheats_off", "Off",
     "list_item", "", nullptr},
    {"id_config_shortcuts_cheats", "id_config_shortcuts_cheats_hold",
     "Hold " SHARE_BUTTON, "list_item", "", nullptr},
    {"id_config_shortcuts_cheats", "id_config_shortcuts_cheats_tap",
     "Tap " SHARE_BUTTON, "list_item", "", nullptr},
#ifdef __ORBIS__
    {"id_config_shortcuts_cheats", "id_config_shortcuts_cheats_double",
     "Double-tap " SHARE_BUTTON, "list_item", "", nullptr},
    {"id_config_shortcuts_cheats", "id_config_shortcuts_cheats_ps",
     "Double-press PS", "list_item", "", nullptr},
#endif
    {"id_config", "id_debug", "Debug", "setting_list",
     "Application and " NAME " controls", "wrench"},
    {"id_debug", "id_close_app", "Close Running App", "button",
     "Closes the foreground application through ShellCore", "close"},
#ifdef __ORBIS__
    {"id_debug", "id_restart_shellui", "Reload ShellUI", "button",
     "Reloads the " NAME " ShellUI worker", "refresh"},
#endif
#ifdef __PROSPERO__
    {"id_debug", "id_restart_shellui", "Reload ShellUI", "button",
     "Restarts ShellUI and loads " NAME " into it again", "refresh"},
#endif
    {"id_debug", "id_restart_daemon", "Restart Daemon", "button",
     "Restarts " NAME " while keeping service payloads running", "sync"},
    {"id_debug", "id_config_debug_inject_shellui", "Load into ShellUI",
     "toggle_switch",
     "Off leaves ShellUI stock from the next load, without this toolbox",
     nullptr},
#ifdef __PROSPERO__
    {"id_debug", "id_config_debug_dump_rnps", "Dump System UI Bundles",
     "toggle_switch",
     "Saves each system UI bundle to " RNPS_DUMP_DIR " as it loads", nullptr},
    {"id_debug", "id_config_debug_log_regmgr", "Log Registry Reads",
     "toggle_switch", "Logs every registry key ShellUI reads", nullptr},
#endif
    {"", "id_tools", "Storage & Tools", "setting_list",
     "Storage overview, temp cleanup, database backup and service check",
     "drive"},
    {"id_tools", "id_tools_storage", "Storage Overview", "button",
     "Shows free space on /user and /data with temp item count", "drive"},
    {"id_tools", "id_tools_cleanup", "Clean Temp & Old Logs", "button",
     "Removes stale temp files and rotated logs without touching saves",
     "trash"},
    {"id_tools", "id_tools_backup_db", "Backup App Database", "button",
     "Saves app.db to " HEN_DIRECTORY "backups/app.db", "download"},
    {"id_tools", "id_tools_revive_services", "Check & Revive Services",
     "button", "Verifies and restarts FTP, BIN Loader, Klog and ELF Loader",
     "services"},
    {"id_tools", "id_tools_close_app", "Close Running Game", "button",
     "Closes the foreground game cleanly", "close"},
    {"", "id_nexhen_debug_settings", "Debug Settings", "link",
     "The console's own debug settings", "wrench"},
    {"", "id_button_update_toolbox", "Update " NAME_SYM, "button",
     "Checks for and installs updates", "update"},
    {"", "id_credits", "About " DISPLAY_NAME, "setting_list",
     "Version and build info", "about"},
};

constexpr bool same(const char *a, const char *b) {
  while (*a && *a == *b) {
    a++;
    b++;
  }

  return *a == *b;
}

constexpr const ToolboxItem &item_for(const char *id) {
  for (const ToolboxItem &item : toolbox_items)
    if (same(item.id, id))
      return item;

  return toolbox_items[0];
}

constexpr const char *icon_for(const ToolboxItem &item) {
  if (item.icon || same(item.type, "list_item") || !*item.parent)
    return item.icon;

  return icon_for(item_for(item.parent));
}

inline constexpr const char *kConfirmPhrase = "OK,Cancel";
inline constexpr const char *kDebugNoticeText =
    "These are the console's own developer settings. Only change something "
    "here if you know what it does, because a wrong setting can cause "
    "problems.";

struct InstalledTitle {
  std::string id;
  std::string name;
};

std::vector<std::string> split_lines(const std::string &blob);
std::vector<std::string> split_fields(const std::string &line, size_t want);
std::string daemon_list(int command);
std::string display_dir(std::string dir);
std::string parent_dir(const std::string &path);

XMLElement *add_row(XMLDocument &doc, XMLElement *list, const char *tag,
                    const std::string &id, const std::string &title,
                    const std::string &second_title, const char *icon);
void add_label(XMLDocument &doc, XMLElement *list, const char *id,
               const std::string &title, bool centered = false);
XMLElement *begin_settings_doc(XMLDocument &doc, const char *id,
                               const std::string &title);
std::string print_settings_doc(XMLDocument &doc);

std::string row_id(const char *prefix, const std::string &key, size_t index);
std::string running_title_id();
bool game_running();

void append_about_page(XMLDocument &doc, XMLElement *list, const char *page);
void append_qr_text(XMLDocument &doc, XMLElement *list, const char *page);
void append_cheats(XMLDocument &doc, XMLElement *list);
void append_packages(XMLDocument &doc, XMLElement *list);
void append_queue(XMLDocument &doc, XMLElement *list);
void append_payloads(XMLDocument &doc, XMLElement *list, bool automatic,
                     bool manager);
bool payload_manager_path(const std::string &path);
bool has_manager_payloads();
void append_plugins(XMLDocument &doc, XMLElement *list);

std::vector<InstalledTitle> read_title_list();

#ifdef __ORBIS__
void append_footer(XMLDocument &doc, XMLElement *list);
std::string decode_hex_id(const std::string &id, const char *prefix);
std::vector<std::string> split_titles(const char *list);
bool cheat_toggle_value(const std::string &id, bool &enabled);
#endif

#ifdef __PROSPERO__
std::string doubled_slashes(const std::string &path);
std::string folder_pick_xml();
#endif
