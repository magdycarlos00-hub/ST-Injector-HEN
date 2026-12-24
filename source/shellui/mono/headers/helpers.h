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

#include "overlay.h"
#include "shellui.h"

inline constexpr const char *kPayloadPrefix = "id_toggle_payload_";
inline constexpr const char *kAutoPayloadPrefix = "id_toggle_auto_payload_";
inline constexpr const char *kPluginPrefix = "id_toggle_plugin_";
inline constexpr const char *kAutoPluginPrefix = "id_toggle_auto_plugin_";
inline constexpr const char *kPluginAutoPage = "id_plugin_auto_page_";
inline constexpr const char *kPluginAutoFile = "plugin_auto_";
inline constexpr const char *kPackagePrefix = "id_pkg_file_";
inline constexpr const char *kQueuePrefix = "id_pkg_queue_";
inline constexpr const char *kPackageSourcePrefix = "id_pkg_source_";
inline constexpr const char *kPackagePagePrefix = "id_pkg_page_";
inline constexpr const char *kPackageAllPrefix = "id_pkg_install_all_";
inline constexpr const char *kPackageSourceFile = "pkg_source_";
inline constexpr const char *kCheatPrefix = "id_cheat_";
inline constexpr const char *kOverlayOrderFile = "overlay_order.xml";
inline constexpr const char *kOverlayOrderPage = "id_overlay_order_page";
inline constexpr const char *kOverlayRowPrefix = "id_overlay_row_";

std::string icon_path(const char *name);

std::string display_version();
bool set_version_string(const char *text);
void restore_version_string();

void run_disc_pass();
void run_clock_pass();
void show_remote_play(MonoObject *scene, MonoObject *element = nullptr);
bool debug_row_needs_notice(MonoObject *element);
bool debug_settings_pressed(MonoObject *scene);
bool debug_notice_accepted();
const char *debug_settings_file();
const char *debug_settings_root();
inline constexpr const char *kDebugSettingsRoot = "id_debug_settings";

size_t cheat_tab_count();
bool step_cheat_tab(int direction);
std::string cheat_page_title();

std::string package_source_key(const std::string &resource);
std::string package_source_xml(const std::string &key);
std::string plugin_auto_key(const std::string &resource);
std::string plugin_auto_xml(const std::string &key);
std::string package_source_root(const std::string &id);

bool is_overlay_order_resource(const std::string &resource);
std::string overlay_order_xml();
int overlay_row_number(const std::string &id);

bool toolbox_root_row(const std::string &id);
int number_setting_index(const std::string &id);
unsigned number_setting(unsigned index);
void save_number_setting(unsigned index, unsigned value);

#ifdef __ORBIS__

struct ToolboxRow {
  std::string tag, id, title, second_title, icon, file, confirm;
};

std::string build_toolbox_xml();
std::string settings_root_xml(const std::string &stock);
bool toolbox_page_rows(const std::string &page, std::vector<ToolboxRow> &rows,
                       bool any_page = false);
bool toolbox_slider_text(const std::string &id, std::string &text);
uint64_t setting_bit(const std::string &id);
bool is_toolbox_placeholder(const std::string &id);
constexpr unsigned kToolboxShift = 8;

int toolbox_command(const std::string &id);
bool queue_toolbox_action(const std::string &id);

void update_title_ids();
void place_title_ids();
void remove_title_ids();
void update_psn_tiles(bool hide);
void refresh_toolbox_shortcut();
void release_toolbox_shortcut();

std::string payload_catalogue_copy();
std::string plugin_catalogue_copy();
std::string cheat_catalogue_copy();
std::string package_catalogue_copy();
std::string package_queue_copy();
unsigned package_catalogue_generation();
unsigned cheat_catalogue_generation();
void request_catalogue_refresh();
void request_storage_refresh();
void notify_rest_prepare();
int plugin_target();

bool queue_payload_action(const std::string &id, const std::string &value);
bool queue_payload_order(const std::vector<std::string> &ids);
bool queue_cheat_action(const std::string &id, const std::string &value);
bool queue_package_action(const std::string &id);
bool queue_package_removal(const std::string &id);

bool payload_toggle_value(const std::string &id, bool &enabled);
bool payload_row_title(const std::string &id, std::string &title);
bool payload_row_key(const std::string &id, std::string &prefix,
                     std::string &key);
bool pending_payload_value(const char *name, bool automatic, bool &enabled,
                           bool plugin = false);

bool cheat_index(const std::string &id, int &index);
bool cheat_catalogue_value(int index, bool &enabled);
bool pending_cheat_value(int index, bool &enabled);
bool is_cheat_page_row(const std::string &id);

std::string package_path(const std::string &id);
std::string queue_target(const std::string &id);
bool package_element_text(const std::string &id, std::string &text);

bool is_overlay_choice(const std::string &id);
int overlay_choice_value(const std::string &id);
bool apply_overlay_choice(const std::string &id, const std::string &value);
int overlay_integer_index(const std::string &id);

inline constexpr unsigned OVERLAY_BIT_LIST_COUNT =
    sizeof(overlay_lists) / sizeof(overlay_lists[0]);
inline constexpr unsigned OVERLAY_DROPDOWN_COUNT =
    OVERLAY_BIT_LIST_COUNT + SHELLUI_NUMBER_COUNT;
inline constexpr unsigned OVERLAY_LIST_COUNT =
    OVERLAY_DROPDOWN_COUNT + SHELLUI_INTEGER_COUNT;

inline const char *OverlayListId(unsigned index) {
  return index < OVERLAY_BIT_LIST_COUNT ? overlay_lists[index].id
         : index < OVERLAY_DROPDOWN_COUNT
             ? shellui_numbers[index - OVERLAY_BIT_LIST_COUNT].id
         : index < OVERLAY_LIST_COUNT
             ? shellui_integer_settings[index - OVERLAY_DROPDOWN_COUNT].id
             : "";
}

#endif

#ifdef __PROSPERO__

typedef struct {
  bool plugin;
  std::string ident;
  std::string file;
  std::string path;
  std::string full_path;
  bool auto_load;
} xml_file_ident;

extern std::vector<xml_file_ident> xml_files;

typedef struct {
  std::string ident;
  std::string file;
  std::string full_path;
} pkg_file_ident;

extern std::vector<pkg_file_ident> pkg_files;
extern std::vector<pkg_file_ident> pkg_queue_rows;
bool package_failed(const std::string &target);
extern std::vector<pkg_file_ident> plugin_rule_rows;

void patch_bundle_strings(unsigned char *buffer, int *size_ptr,
                          int actual_size);

void dump_rnps_bundle(const unsigned char *bundle, size_t size);

std::string build_toolbox_xml_for_root(const char *root_id);
std::string stock_debug_xml(const std::string &stock);
std::string build_toolbox_page_xml(const std::string &page);

void generate_toolbox_xml(std::string &xml_string);
void generate_pkg_installer_xml(std::string &xml_string);
void generate_pkg_queue_xml(std::string &xml_string);
void generate_payloads_menu_xml(std::string &xml_string);
void generate_payloads_xml(std::string &xml_string, bool auto_load);
void generate_manager_payloads_xml(std::string &xml_string);
void generate_plugins_xml(std::string &xml_string);
void generate_cheats_xml(std::string &xml_string, bool shortcut);
void generate_config_xml(std::string &xml_string);

constexpr float kRowPitchTall = 130.0f;
constexpr float kRowPitchCompact = 97.0f;

float row_offset(const std::string &id);

struct SliderSpec {
  const char *page;
  const char *id;
  const char *title;
  const char *second_title;
  const char *icon;
  const char *config;
  int min;
  int max;
  int step;
  int fallback;
};

extern const SliderSpec slider_items[];
extern const size_t slider_item_count;

#endif
