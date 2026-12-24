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
#include "shellui.h"

#ifdef __ORBIS__

extern shellui_context *api;
void notify_line(const char *text);
bool install_mono_hooks();
void shutdown_mono();
uint64_t shellui_options();
bool home_finished();
void queue_setting(uint64_t bit, bool enabled);
unsigned shellui_integer_value(unsigned index);
void queue_integer_setting(unsigned index, unsigned value);
unsigned shellui_number_value(unsigned index);
void queue_number(unsigned index, unsigned value);

class MonoHookScope {
public:
  MonoHookScope() { __atomic_add_fetch(&api->ui_active, 1, __ATOMIC_ACQ_REL); }
  ~MonoHookScope() { __atomic_sub_fetch(&api->ui_active, 1, __ATOMIC_RELEASE); }

  MonoHookScope(const MonoHookScope &) = delete;
  MonoHookScope &operator=(const MonoHookScope &) = delete;
};

#endif

#ifdef __PROSPERO__

inline uint64_t (*GetManifestResourceStream_orig)(
    uint64_t inst, MonoString *FileName) = nullptr;
uint64_t manifest_stream_detour(uint64_t inst, MonoString *FileName);

inline MonoString *(*JToken_ToString_orig)(MonoObject *instance) = nullptr;
MonoString *jtoken_to_string_detour(MonoObject *instance);

inline MonoString *(*GetSystemSoftwareVersionSync_orig)(MonoObject *instance) =
    nullptr;
MonoString *system_version_detour(MonoObject *instance);

inline std::string system_version_label;

inline std::vector<std::string> cheat_enabled_ids;

inline MonoString *(*JsonConvert_SerializeObject_orig)(MonoObject *value) =
    nullptr;
MonoString *json_serialize_detour(MonoObject *value);

const char *debug_settings_boot_uri();

inline bool (*bootHelper_orig)(MonoString *uri, int opt,
                               MonoString *titleIdForBootAction) = nullptr;

bool boot_helper_detour(MonoString *uri, int opt,
                        MonoString *titleIdForBootAction);

inline bool (*bootHelperOld_orig)(MonoString *uri, int opt) = nullptr;

bool boot_helper_old_detour(MonoString *uri, int opt);

inline bool boot_available() { return bootHelper_orig || bootHelperOld_orig; }

inline bool boot_uri(MonoString *uri, int opt, MonoString *title) {
  if (bootHelper_orig)
    return bootHelper_orig(uri, opt, title);

  return bootHelperOld_orig && bootHelperOld_orig(uri, opt);
}

inline void (*PowerTerminate_orig)() = nullptr;

void power_terminate_detour();

inline void (*createJson_orig)(MonoObject *, MonoObject *array, MonoString *id,
                               MonoString *label, MonoString *actionUrl,
                               MonoString *actionId, MonoString *messageId,
                               MonoObject *subMenu, bool enable) = nullptr;

void create_json_detour(MonoObject *inst, MonoObject *array, MonoString *id,
                        MonoString *label, MonoString *actionUrl,
                        MonoString *actionId, MonoString *messageId,
                        MonoObject *subMenu, bool enable);

inline int (*OnPress_orig)(MonoObject *Instance, MonoObject *element,
                           MonoObject *e) = nullptr;
int on_press_detour(MonoObject *Instance, MonoObject *element, MonoObject *e);

inline int (*OnPreCreate_orig)(MonoObject *Instance,
                               MonoObject *element) = nullptr;
int on_pre_create_detour(MonoObject *Instance, MonoObject *element);

inline MonoString *(*CxmlUri_orig)(MonoObject *Instance,
                                   MonoString *uri) = nullptr;
MonoString *cxml_uri_detour(MonoObject *Instance, MonoString *uri);

inline void (*CallDecrypt_orig)(MonoArray *bundleData, int bundleOffset,
                                int bundleSize, int *payloadOffset,
                                int *realPayloadSize) = nullptr;
void call_decrypt_detour(MonoArray *bundleData, int bundleOffset,
                         int bundleSize, int *payloadOffset,
                         int *realPayloadSize);

int ioctl_detour(int fd, unsigned long request, void *argp);

extern bool pre_4xx;
extern bool post_11xx;
extern bool dump_rnps_bundles;
extern bool log_regmgr_keys;

extern MonoObject *Game;

extern std::atomic<bool> show_title_ids;

inline void (*OnShareButton_orig)(MonoObject *data) = nullptr;
inline int (*SblAllowDebugMenu_orig)() = nullptr;
inline int (*SblAllowMinimumDebugMenu_orig)() = nullptr;
inline void (*CaptureScreen_orig)(MonoObject *instance, int user, long device,
                                  int type, MonoString *format,
                                  MonoObject *capacity) = nullptr;
inline void (*CaptureScreenOld_orig)(MonoObject *instance, int user,
                                     long device, int type,
                                     MonoObject *capacity) = nullptr;
bool install_share_hooks();
void on_share_button_detour(MonoObject *data);
int sbl_debug_menu_detour();
int sbl_minimum_debug_menu_detour();
void capture_screen_detour(MonoObject *instance, int user, long device,
                           int type, MonoString *format, MonoObject *capacity);
void capture_screen_old_detour(MonoObject *instance, int user, long device,
                               int type, MonoObject *capacity);

inline int (*sys_regmgr_call)(long op, long key, int *result, int *value,
                              long size) = nullptr;
int sceRegMgrGetInt_Hook(long key, int *value);

inline void (*SetIconSource_orig)(MonoObject *instance,
                                  MonoObject *source) = nullptr;
inline void (*SetInvertedIconSource)(MonoObject *instance,
                                     MonoObject *source) = nullptr;
void set_icon_source_detour(MonoObject *instance, MonoObject *source);

inline void (*OnRender_orig)(MonoObject *instance) = nullptr;
void on_render_detour(MonoObject *instance);

#endif
