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

#ifdef __ORBIS__

inline shellui_feature *features() {
  return (shellui_feature *)((char *)api + SHELLUI_FEATURE_OFFSET);
}

template <typename T> inline T original(unsigned index) {
  return reinterpret_cast<T>(features()[index].code.hook.trampoline);
}

inline bool stopping() {
  return __atomic_load_n(&api->ui_stop, __ATOMIC_ACQUIRE) != 0;
}

bool add_feature(MonoImage *image, const char *space, const char *klass,
                 const char *method, int argc, void *callback,
                 unsigned *index = nullptr);
extern bool (*boot_and_add)(MonoString *, void *, void *);
void set_overlay_list_value(MonoObject *element, const char *id);
void set_setting_element_value(MonoObject *element, uint64_t bit);
extern uint32_t overlay_list_elements[OVERLAY_DROPDOWN_COUNT];
extern uint32_t package_elements[67];
extern uint32_t payload_elements[640];
extern uint32_t setting_elements[SHELLUI_SETTING_COUNT];
extern bool setting_fresh[SHELLUI_SETTING_COUNT];

const char *toolbox_page(const std::string &section);
void queue_quick_menu_hooks();
void refresh_quick_menu(bool remove = false);
void update_quick_menu();

void create_slider_row(MonoObject *element, unsigned index);
void release_slider_row(unsigned index);
void sync_slider_rows();

void handle_pad_buttons();
void refresh_soon();
void sync_debug_row();
void sync_footer_hints();
void sync_setting_elements();

#endif

#ifdef __PROSPERO__

constexpr float kSliderWidth = 460.0f;
constexpr float kSliderHeight = 48.0f;
constexpr float kSliderRowRight = 1595.0f;
constexpr float kSliderFirstRowCenter = 271.0f;
constexpr float kSliderRowPitch = 130.0f;
constexpr float kSliderListInset = 21.0f;
constexpr float kListFirstRowCenter = 65.0f;

constexpr int kSliderSettleFrames = 20;
constexpr int kTransitionFade = 1;
constexpr int kRefreshPushDelay = 24;
constexpr int kRefreshQueueDelay = 2;
constexpr int kPadSquare = 0x10;
constexpr int kPadTriangle = 0x20;
constexpr int kPadL1 = 0x400;
constexpr int kPadR1 = 0x800;
constexpr int kGuideEnter = 0;
constexpr int kGuideBack = 1;
constexpr int kGuideTriangle = 2;
constexpr int kGuideSquare = 3;
constexpr int kGuideL1 = 4;
constexpr int kGuideR1 = 5;
constexpr const char *kHintName = "nexhen_hints";
constexpr const char *kHintRightName = "nexhen_hints_right";
constexpr float kHintLeft = 12.0f;
constexpr float kHintTop = 1038.0f;
constexpr float kHintWidth = 760.0f;
constexpr float kHintScale = 0.80f;
constexpr float kHintRightStart = 1500.0f;
constexpr float kHintLeadPad = 8.0f;
constexpr float kHintRightEdge = 1920.0f - kHintLeft - kHintLeadPad;
constexpr int kHintRightSettle = 120;
constexpr float kSliderValueRise = 22.0f;
constexpr float kSliderDigitHalf = 7.5f;
constexpr float kSliderBoundDrop = 30.0f;
constexpr float kSliderBoundDigit = 10.0f;
constexpr int kSliderValueSize = 26;
constexpr int kSliderBoundSize = 18;

void queue_page_refresh(MonoObject *element, const char *page);
void run_pending_page_refresh();
void sync_debug_row();
extern uint32_t refresh_manager;

void align_right_hints();
void drop_hint_strip();
void spawn_hint_strip(MonoObject *page);
MonoObject *find_descendant(MonoObject *widget, const char *name,
                            int depth = 0);
MonoObject *widget_child_at(MonoObject *widget, int index);

void flush_sliders();
void focus_slider(size_t index);
void save_sliders();
size_t slider_spec_index(const std::string &id);
void spawn_slider(MonoObject *page, size_t index, int row_index);
void track_slider_element(size_t index, MonoObject *element);
extern bool slider_probed;
extern int slider_row;

MonoObject *current_setting_page();
std::string focused_item_id();
MonoClass *settings_class(const char *name);
extern bool cheats_served_shortcut;
extern int debug_row_checks;
extern std::string open_page;
extern std::string pending_focus;
extern std::map<std::string, std::string> served_page_xml;
extern MonoMethod *set_value_method;

#endif

bool is_qr_row(const std::string &id);
bool create_qr_row(MonoObject *owner, const std::string &id);
void sync_qr_page(MonoObject *scene, const std::string &page);
