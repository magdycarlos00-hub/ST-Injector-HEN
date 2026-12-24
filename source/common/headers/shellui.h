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

#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/types.h>

#include "globals.h"
#include "hooks.h"

#define SHELLUI_OPTION_OVERLAY 1u
#define SHELLUI_OPTION_TITLE_IDS 2u
#define SHELLUI_OPTION_FTPSRV 4u
#define SHELLUI_OPTION_KLOGSRV 8u
#define SHELLUI_OPTION_GDBSRV 16u
#define SHELLUI_OPTION_GAME (1u << 5)
#define SHELLUI_OPTION_CPU (1u << 6)
#define SHELLUI_OPTION_SOC (1u << 7)
#define SHELLUI_OPTION_RUNTIME (1u << 8)
#define SHELLUI_OPTION_CPU_FREQ (1u << 9)
#define SHELLUI_OPTION_RAM (1u << 10)
#define SHELLUI_OPTION_VRAM (1u << 11)
#define SHELLUI_OPTION_IP (1u << 12)
#define SHELLUI_OPTION_RIGHT (1u << 13)
#define SHELLUI_OPTION_BOTTOM (1u << 14)
#define SHELLUI_OPTION_CENTER (1u << 15)
#define SHELLUI_OPTION_BACKGROUND (1u << 16)
#define SHELLUI_OPTION_FAHRENHEIT (1u << 17)
#define SHELLUI_OPTION_FPS (1u << 18)
#define SHELLUI_OPTION_MOUNTS (1u << 19)
#define SHELLUI_OPTION_ELFLDR (1u << 20)
#define SHELLUI_COLOR_COUNT 10u
#define SHELLUI_FAN_INDEX SHELLUI_COLOR_COUNT
#define SHELLUI_INTEGER_COUNT (SHELLUI_COLOR_COUNT + 1u)
#define SHELLUI_OPTION_FAN (1u << 21)
#define SHELLUI_OPTION_BINSRV (1u << 22)
#define SHELLUI_OVERLAY_ROWS 11u
#define SHELLUI_FPS_HEADSET 0xffffffffu
#define SHELLUI_OVERLAY_ORDERS 39916800u
#define SHELLUI_NUMBER_ORDER 0u
#define SHELLUI_NUMBER_TEXT_SIZE 1u
#define SHELLUI_NUMBER_SHORTCUT_TOOLBOX 2u
#define SHELLUI_NUMBER_SHORTCUT_CHEATS 3u
#define SHELLUI_NUMBER_DEBUG_MENU 4u
#define SHELLUI_NUMBER_DEBUG_WARNED 7u
#define SHELLUI_NUMBER_CHEAT_SOURCE 8u
#define SHELLUI_NUMBER_COUNT 9u
#define SHELLUI_CHEAT_SOURCES 3u
#define SHELLUI_CLOCK_NETWORK 0u
#define SHELLUI_CLOCK_FAKE 1u
#define SHELLUI_CLOCK_FAKE_TEXT "2025/01/01"
#define SHELLUI_DEBUG_MENU_OFF 0u
#define SHELLUI_DEBUG_MENU_MINI 1u
#define SHELLUI_DEBUG_MENU_FULL 2u
#define SHELLUI_SHORTCUT_HOLD 1u
#define SHELLUI_SHORTCUT_TAP 2u

#ifdef __ORBIS__
#define SHELLUI_SHORTCUT_DOUBLE 3u
#define SHELLUI_SHORTCUT_PS 4u
#define SHELLUI_SHORTCUT_CHOICES 5u
#else
#define SHELLUI_SHORTCUT_CHOICES 3u
#endif
#define SHELLUI_OPTION_DISC_CLOSE (1u << 23)
#define SHELLUI_OPTION_DISC_EJECT (1u << 24)
#define SHELLUI_OPTION_CPU_AVERAGE (1u << 25)
#define SHELLUI_OPTION_THREADS (1u << 26)
#define SHELLUI_OPTION_RAM_PERCENT (1u << 27)
#define SHELLUI_OPTION_VRAM_PERCENT (1u << 28)
#define SHELLUI_OPTION_RAM_SIZE (1u << 29)
#define SHELLUI_OPTION_VRAM_SIZE (1u << 30)
#define SHELLUI_OPTION_RPCSRV (1u << 31)
#define SHELLUI_OPTION_WEBSRV (1ull << 32)
#define SHELLUI_OPTION_SHSRV (1ull << 33)
#define SHELLUI_OPTION_FRAME_TIME (1ull << 34)
#define SHELLUI_OPTION_FPS_MIN (1ull << 35)
#define SHELLUI_OPTION_FPS_AVERAGE (1ull << 36)
#define SHELLUI_OPTION_UPTIME (1ull << 37)
#define SHELLUI_OPTION_HIDE_PSN (1ull << 38)

#ifdef __cplusplus

#include "config.h"

struct ShellUISetting {
  uint64_t bit;
  const char *key, *id;
};

inline constexpr ShellUISetting shellui_settings[] = {
    {SHELLUI_OPTION_OVERLAY, "home_screen.dev_panel",
     "id_config_home_screen_dev_panel"},
    {SHELLUI_OPTION_TITLE_IDS, "home_screen.show_title_ids",
     "id_config_home_screen_show_title_ids"},
    {SHELLUI_OPTION_FTPSRV, "services.ftpsrv", "id_config_services_ftpsrv"},
    {SHELLUI_OPTION_KLOGSRV, "services.klogsrv", "id_config_services_klogsrv"},
    {SHELLUI_OPTION_WEBSRV, "services.websrv", "id_config_services_websrv"},
    {SHELLUI_OPTION_SHSRV, "services.shsrv", "id_config_services_shsrv"},
    {SHELLUI_OPTION_GDBSRV, "services.gdbsrv", "id_config_services_gdbsrv"},
    {SHELLUI_OPTION_ELFLDR, "services.elfldr", "id_config_services_elfldr"},
#ifdef __ORBIS__
    {SHELLUI_OPTION_BINSRV, "services.binsrv", "id_config_services_binsrv"},
    {SHELLUI_OPTION_HIDE_PSN, "home_screen.hide_psn_tiles",
     "id_config_home_screen_hide_psn_tiles"},
#endif
    {SHELLUI_OPTION_RPCSRV, "services.rpcsrv", "id_config_services_rpcsrv"},
    {SHELLUI_OPTION_GAME, "overlay.enable", "id_config_overlay_enable"},
    {SHELLUI_OPTION_FPS, "overlay.fps", "id_config_overlay_fps"},
    {SHELLUI_OPTION_FRAME_TIME, "overlay.frame_time",
     "id_config_overlay_frame_time"},
    {SHELLUI_OPTION_FPS_MIN, "overlay.fps_min", "id_config_overlay_fps_min"},
    {SHELLUI_OPTION_FPS_AVERAGE, "overlay.fps_average",
     "id_config_overlay_fps_average"},
    {SHELLUI_OPTION_UPTIME, "overlay.uptime", "id_config_overlay_uptime"},
    {SHELLUI_OPTION_CPU, "overlay.temps.cpu", ""},
    {SHELLUI_OPTION_SOC, "overlay.temps.soc", ""},
    {SHELLUI_OPTION_RUNTIME, "overlay.runtime", "id_config_overlay_runtime"},
    {SHELLUI_OPTION_CPU_FREQ, "overlay.cpu_freq", "id_config_overlay_cpu_freq"},
    {SHELLUI_OPTION_CPU_AVERAGE, "overlay.cpu_average",
     "id_config_overlay_cpu_average"},
    {SHELLUI_OPTION_THREADS, "overlay.threads", "id_config_overlay_threads"},
    {SHELLUI_OPTION_RAM, "overlay.ram", ""},
    {SHELLUI_OPTION_RAM_SIZE, "overlay.ram_size", ""},
    {SHELLUI_OPTION_RAM_PERCENT, "overlay.ram_percent", ""},
    {SHELLUI_OPTION_VRAM, "overlay.vram", ""},
    {SHELLUI_OPTION_VRAM_SIZE, "overlay.vram_size", ""},
    {SHELLUI_OPTION_VRAM_PERCENT, "overlay.vram_percent", ""},
    {SHELLUI_OPTION_IP, "overlay.ip", "id_config_overlay_ip"},
    {SHELLUI_OPTION_RIGHT, "overlay.position.right", ""},
    {SHELLUI_OPTION_BOTTOM, "overlay.position.bottom", ""},
    {SHELLUI_OPTION_CENTER, "overlay.position.center", ""},
    {SHELLUI_OPTION_BACKGROUND, "overlay.background",
     "id_config_overlay_background"},
    {SHELLUI_OPTION_FAHRENHEIT, "overlay.temps.fahrenheit",
     "id_config_overlay_fahrenheit"},
    {SHELLUI_OPTION_FAN, "overlay.fan", "id_config_overlay_fan"},
    {SHELLUI_OPTION_MOUNTS, "mounts.external", "id_config_mounts_external"},
    {SHELLUI_OPTION_DISC_CLOSE, "disc.close_player",
     "id_config_disc_close_player"},
    {SHELLUI_OPTION_DISC_EJECT, "disc.eject", "id_config_disc_eject"},
};

inline constexpr unsigned SHELLUI_SETTING_COUNT =
    sizeof(shellui_settings) / sizeof(shellui_settings[0]);

struct ShellUIIntegerSetting {
  const char *key, *id;
  unsigned maximum, step;
  unsigned minimum = 0;
};

inline constexpr ShellUIIntegerSetting shellui_integer_settings[] = {
    {"overlay.color.label.r", "id_color_label_r", 255, 5},
    {"overlay.color.label.g", "id_color_label_g", 255, 5},
    {"overlay.color.label.b", "id_color_label_b", 255, 5},
    {"overlay.color.value.r", "id_color_value_r", 255, 5},
    {"overlay.color.value.g", "id_color_value_g", 255, 5},
    {"overlay.color.value.b", "id_color_value_b", 255, 5},
    {"overlay.color.background.r", "id_color_bg_r", 255, 5},
    {"overlay.color.background.g", "id_color_bg_g", 255, 5},
    {"overlay.color.background.b", "id_color_bg_b", 255, 5},
    {"overlay.color.background.a", "id_color_bg_a", 100, 5},
    {"fan.target", "id_config_fan_target", FAN_TARGET_MAX, 1, FAN_TARGET_MIN},
};

static_assert(sizeof(shellui_integer_settings) /
                      sizeof(shellui_integer_settings[0]) ==
                  SHELLUI_INTEGER_COUNT,
              "ShellUI integer settings ABI");

inline unsigned shellui_integer_default(unsigned index) {
  return (unsigned)config_default_number(shellui_integer_settings[index].key);
}

struct ShellUINumber {
  const char *key, *id;
  unsigned maximum;
};

inline constexpr ShellUINumber shellui_numbers[] = {
    {"overlay.order", "", SHELLUI_OVERLAY_ORDERS - 1},
    {"overlay.text_size", "id_config_overlay_text_size", 2},
    {"shortcuts.toolbox", "id_config_shortcuts_toolbox",
     SHELLUI_SHORTCUT_CHOICES - 1},
    {"shortcuts.cheats", "id_config_shortcuts_cheats",
     SHELLUI_SHORTCUT_CHOICES - 1},
    {"debug.menu", "id_config_debug_menu", SHELLUI_DEBUG_MENU_FULL},
    {"datetime.source", "id_config_datetime_source", SHELLUI_CLOCK_FAKE},
    {"datetime.auto", "id_config_datetime_auto", 1},
    {"debug.warned", "", 1},
    {"cheats.source", "id_config_cheats_source", SHELLUI_CHEAT_SOURCES - 1},
};

static_assert(sizeof(shellui_numbers) / sizeof(shellui_numbers[0]) ==
                  SHELLUI_NUMBER_COUNT,
              "ShellUI number settings ABI");

#endif

#ifdef __ORBIS__

#define SHELLUI_TID "NPXS20001"
#define DISC_PLAYER_TID "NPXS20113"

#define SHELLUI_CONTEXT_MAGIC 0x4e585348u
#define SHELLUI_STOP_MAGIC 0x4e585354u
#define SHELLUI_STATUS_MAGIC 0x4e585351u
#define SHELLUI_LOGS_MAGIC 0x4e58534cu
#define SHELLUI_LOGS_READ_MAGIC 0x4e585352u
#define SHELLUI_FPS_MAGIC 0x4e585346u
#define SHELLUI_SET_MAGIC 0x4e585345u
#define SHELLUI_SET_OPTIONS 1u
#define SHELLUI_SET_COLORS 2u
#define SHELLUI_SET_FAN 3u
#define SHELLUI_SET_NUMBERS 4u
#define SHELLUI_LOG_CHUNK 4096u
#define SHELLUI_LOG_OFFSET 0x1000
#define SHELLUI_LOG_SIZE 8192u
#define SHELLUI_FEATURE_VERSION 1u
#define SHELLUI_FEATURE_OFFSET 0x3000u
#define SHELLUI_FEATURE_MAX 40u

struct shellui_feature {
  uint32_t kind;
  uint32_t reserved;

  union {
    struct detour_hook hook;
    struct code_patch patch;
  } code;
};

struct shellui_context {
  uint32_t magic;
  volatile uint32_t ready;
  volatile int create_result;
  volatile int notification_result;
  int (*notify_fn)(int, void *, size_t, int);
  int (*attr_init)(void *);
  int (*attr_stack)(void *, size_t);
  int (*attr_destroy)(void *);
  int (*pthread_create)(void *, const void *, void *(*)(void *), void *,
                        const char *);
  int (*socket_fn)(int, int, int);
  int (*bind_fn)(int, const struct sockaddr *, socklen_t);
  int (*connect_fn)(int, const struct sockaddr *, socklen_t);
  int (*close_fn)(int);
  int (*open_fn)(const char *, int, ...);
  ssize_t (*read_fn)(int, void *, size_t);
  ssize_t (*send_fn)(int, const void *, size_t, int);
  int (*kill_fn)(pid_t, int);
  int (*setsockopt_fn)(int, int, int, const void *, socklen_t);
  int (*usleep_fn)(unsigned);
  int (*attr_detach)(void *, int);
  int (*thr_self_fn)(long *);
  ssize_t (*recvfrom_fn)(int, void *, size_t, int, struct sockaddr *,
                         socklen_t *);
  ssize_t (*sendto_fn)(int, const void *, size_t, int, const struct sockaddr *,
                       socklen_t);
  uintptr_t image;
  size_t image_size;
  size_t context_size;
  long worker_tid;
  const char *(*sandbox_word)(void);
  int (*cpu_temperature)(int *);
  int (*net_info)(int, void *);
  uintptr_t ui_target;
  uintptr_t ui_callback;
  uintptr_t ui_trampoline;
  uint32_t ui_patch_size;
  unsigned char ui_original[32];
  volatile uint32_t ui_active;
  volatile uint32_t ui_installed;
  volatile uint32_t ui_stop;
  volatile uint32_t ui_clean;
  volatile uint32_t log_write, log_read, log_lock;
  int (*soc_temperature)(int, int *);
  volatile uint64_t ui_options;
  uint32_t feature_version, feature_count;
  volatile int32_t game_app;
  volatile uint32_t fps_sequence;
  volatile int32_t fps_app;
  volatile uint32_t fps_centihz, fps_second;
  uintptr_t (*pthread_self_fn)(void);
  int (*pthread_detach_fn)(uintptr_t);
  volatile uint32_t overlay_colors[SHELLUI_COLOR_COUNT];
  volatile uint32_t fan_target, fan_stock;
  volatile uint32_t numbers[SHELLUI_NUMBER_COUNT];
  int (*getsockname_fn)(int, struct sockaddr *, socklen_t *);
};

struct shellui_logs_reply {
  uint32_t pending;
  int32_t game_app;
};

struct shellui_logs_read_request {
  uint32_t magic;
  uint32_t limit;
};

struct shellui_logs_read_reply {
  uint32_t length;
  char text[SHELLUI_LOG_CHUNK];
};

struct shellui_fps_request {
  uint32_t magic;
  int32_t app;
  uint32_t centihz;
  uint32_t second;
};

struct shellui_set_request {
  uint32_t magic;
  uint32_t kind;
  uint32_t values[SHELLUI_COLOR_COUNT];
};

int worker_start(pid_t pid, uint8_t *elf, size_t elf_size);
int worker_stop(pid_t pid, uintptr_t context);
int worker_adopt(pid_t pid, uintptr_t context);
void worker_forget(void);
void worker_flush_logs(void);
void worker_set_options(uint64_t options);
void worker_set_colors(const uint32_t *colors);
void worker_set_fan(uint32_t target, uint32_t stock);
void worker_set_numbers(const uint32_t *numbers);
int worker_game_app(void);
void worker_publish_fps(int app, uint32_t centihz, uint32_t second);

#ifdef __cplusplus

bool inject_shellui(uint8_t *data, size_t size);
bool shellui_active();
bool stop_shellui();
bool wait_shellui(pid_t daemon);
bool adopt_shellui();

#endif

#endif

#ifdef __PROSPERO__

#define SHELLUI_TID "NPXS40087"
#define DISC_PLAYER_TID "NPXS40140"

#endif

#ifdef __cplusplus
int launch_by_uri(const char *uri);
#endif
