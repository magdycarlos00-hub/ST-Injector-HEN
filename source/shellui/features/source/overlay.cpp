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
#include "shellui.h"
#include "system.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"

#include "overlay.h"
#include "shellui_hooks.h"
#include "utilities.h"

#include "overlay_internal.h"
#include <time.h>

#ifdef __PROSPERO__
#include <sys/ioctl.h>
#include <sys/statvfs.h>
#endif

using namespace overlay_detail;

namespace {
uint32_t keep(MonoObject *object) {
  return object ? mono_gchandle_new(object, 1) : 0;
}

MonoClass *label_class() { return pui_class(pui_ui2, "Label"); }
MonoClass *panel_class() { return pui_class(pui_ui2, "Panel"); }

constexpr unsigned position_bits[overlay_position_choices] = {
    0,
    SHELLUI_OPTION_RIGHT,
    SHELLUI_OPTION_BOTTOM,
    SHELLUI_OPTION_BOTTOM | SHELLUI_OPTION_RIGHT,
    SHELLUI_OPTION_CENTER,
    SHELLUI_OPTION_BOTTOM | SHELLUI_OPTION_CENTER,
};
}

MonoClass *widget_class() { return pui_class(pui_ui2, "Widget"); }

void set_text(MonoObject *label, const char *text) {
  Set_Property(label_class(), label, "Text",
               mono_string_new(Root_Domain, text));
}

#ifdef __ORBIS__

static std::string outbound_address() {
  if (!api->getsockname_fn)
    return "";

  int fd = api->socket_fn(AF_INET, SOCK_DGRAM, 0);

  if (fd < 0)
    return "";

  unsigned short port = 53;
  struct sockaddr_in peer = {0};
  struct sockaddr_in local = {0};
  socklen_t size = sizeof(local);

  peer.sin_family = AF_INET;
  peer.sin_addr.s_addr = 0x08080808;
  peer.sin_port = (port >> 8) | (port << 8);

  bool connected = !api->connect_fn(fd, (struct sockaddr *)&peer, sizeof(peer));
  bool named =
      connected && !api->getsockname_fn(fd, (struct sockaddr *)&local, &size);

  api->close_fn(fd);

  if (!named || !local.sin_addr.s_addr)
    return "";

  const uint8_t *octets = (const uint8_t *)&local.sin_addr.s_addr;
  char text[16];

  snprintf(text, sizeof(text), "%u.%u.%u.%u", octets[0], octets[1], octets[2],
           octets[3]);

  return text;
}

#endif

std::string net_text(int code) {
#ifdef __ORBIS__
  union {
    char bytes[256];
    uint64_t alignment;
  } info{};

  bool wants_address = code == NET_CTL_INFO_IP_ADDRESS;

  int result = api->net_info ? api->net_info(code, &info) : -1;

  if (result)
    return wants_address ? outbound_address() : "";

  info.bytes[sizeof(info.bytes) - 1] = 0;

  std::string text = info.bytes;

  if (wants_address && (text.empty() || text == "0.0.0.0")) {
    std::string routed = outbound_address();

    if (!routed.empty())
      return routed;
  }

  return text;
#endif
#ifdef __PROSPERO__
  SceNetCtlInfo info{};

  if (sceNetCtlGetInfo(code, &info) < 0)
    return "";

  const char *text = (const char *)info._pad;

  return std::string(text, strnlen(text, sizeof(info._pad) - 1));
#endif
}

std::string system_name_text() {
  char name[65]{};

  if (sceSystemServiceParamGetString(SYSTEM_SERVICE_PARAM_ID_SYSTEM_NAME, name,
                                     sizeof(name)) != 0)
    return "";

  return std::string(name, strnlen(name, sizeof(name) - 1));
}

MonoObject *scene_root(const char *path) {
  MonoClass *manager =
      mono_class_from_name(AppSystem_img, appsystem_namespace, "LayerManager");
  MonoRoot name((MonoObject *)mono_string_new(Root_Domain, path));
  void *args[] = {name.get()};
  MonoRoot scene(
      invoke_managed(manager ? mono_class_get_method_from_name(
                                   manager, "FindContainerSceneByPath", 1)
                             : nullptr,
                     nullptr, args));

  if (!scene.get())
    return nullptr;

#ifdef __ORBIS__
  MonoClass *klass = mono_object_get_class(scene.get());
#endif
#ifdef __PROSPERO__
  MonoClass *klass = pui_class(pui_ui2, "Scene");
#endif

  return Get_Property<MonoObject *>(klass, scene.get(), "RootWidget");
}

OverlaySettings overlay_settings() {
  OverlaySettings settings{};

#ifdef __ORBIS__
  settings.options = shellui_options();

  for (unsigned i = 0; i < SHELLUI_COLOR_COUNT; i++)
    settings.colors[i] = shellui_integer_value(i);

  settings.order = shellui_number_value(SHELLUI_NUMBER_ORDER);
  settings.text_size = shellui_number_value(SHELLUI_NUMBER_TEXT_SIZE);
#endif
#ifdef __PROSPERO__
  config_map values = read_config();

  for (const ShellUISetting &setting : shellui_settings)
    if (config_flag(values, setting.key))
      settings.options |= setting.bit;

  for (unsigned i = 0; i < SHELLUI_COLOR_COUNT; i++) {
    int maximum = (int)shellui_integer_settings[i].maximum;
    int value = config_number(values, shellui_integer_settings[i].key,
                              (int)shellui_integer_default(i));

    settings.colors[i] = value < 0 ? 0 : value > maximum ? maximum : value;
  }

  auto number = [&](unsigned index) {
    const ShellUINumber &entry = shellui_numbers[index];
    const int fallback = config_default_number(entry.key);
    int value = config_number(values, entry.key, fallback);

    return value < 0 || (unsigned)value > entry.maximum ? (unsigned)fallback
                                                        : (unsigned)value;
  };

  settings.order = number(SHELLUI_NUMBER_ORDER);
  settings.text_size = number(SHELLUI_NUMBER_TEXT_SIZE);
#endif

  return settings;
}

unsigned overlay_temps_choice(unsigned options) {
  return ((options & SHELLUI_OPTION_CPU) ? 1u : 0u) |
         ((options & SHELLUI_OPTION_SOC) ? 2u : 0u);
}

unsigned overlay_temps_bits(unsigned choice) {
  return ((choice & 1u) ? SHELLUI_OPTION_CPU : 0u) |
         ((choice & 2u) ? SHELLUI_OPTION_SOC : 0u);
}

unsigned overlay_position_choice(unsigned options) {
  if (options & SHELLUI_OPTION_CENTER)
    return (options & SHELLUI_OPTION_BOTTOM) ? 5 : 4;

  return ((options & SHELLUI_OPTION_RIGHT) ? 1u : 0u) |
         ((options & SHELLUI_OPTION_BOTTOM) ? 2u : 0u);
}

unsigned overlay_position_bits(unsigned choice) {
  return choice < overlay_position_choices ? position_bits[choice] : 0;
}

static unsigned memory_choice(unsigned options, unsigned shown, unsigned size,
                              unsigned percent) {
  if (!(options & shown))
    return 0;

  if (!(options & percent))
    return (options & size) ? 1 : 4;

  return (options & size) ? 2 : 3;
}

static unsigned memory_bits(unsigned choice, unsigned shown, unsigned size,
                            unsigned percent) {
  return (choice ? shown : 0u) | (choice == 1 || choice == 2 ? size : 0u) |
         (choice == 2 || choice == 3 ? percent : 0u);
}

unsigned overlay_ram_choice(unsigned options) {
  return memory_choice(options, SHELLUI_OPTION_RAM, SHELLUI_OPTION_RAM_SIZE,
                       SHELLUI_OPTION_RAM_PERCENT);
}

unsigned overlay_ram_bits(unsigned choice) {
  return memory_bits(choice, SHELLUI_OPTION_RAM, SHELLUI_OPTION_RAM_SIZE,
                     SHELLUI_OPTION_RAM_PERCENT);
}

unsigned overlay_vram_choice(unsigned options) {
  return memory_choice(options, SHELLUI_OPTION_VRAM, SHELLUI_OPTION_VRAM_SIZE,
                       SHELLUI_OPTION_VRAM_PERCENT);
}

unsigned overlay_vram_bits(unsigned choice) {
  return memory_bits(choice, SHELLUI_OPTION_VRAM, SHELLUI_OPTION_VRAM_SIZE,
                     SHELLUI_OPTION_VRAM_PERCENT);
}

std::string console_ip_address() {
  std::string address = net_text(NET_CTL_INFO_IP_ADDRESS);

  return address == "0.0.0.0" ? std::string() : address;
}

namespace {
enum Reading {
  kFps,
  kAverage,
  kFrequency,
  kThreads,
  kCpu,
  kSoc,
  kFan,
  kRam,
  kVram,
  kRuntime,
  kIp,
  kOrderableCount,
  kFrameTime = kOrderableCount,
  kFpsMin,
  kFpsAverage,
  kUptime,
  kReadingCount
};

enum Group { kPerformance, kThermals, kMemory, kSession };

struct OverlayItem {
  uint64_t bit;
  const char *caption;
  const char *caption_id;
  const char *value_id;
  const char *name;
  Group group;
};

static_assert(kOrderableCount == SHELLUI_OVERLAY_ROWS, "overlay order rows");

constexpr OverlayItem overlay_items[kReadingCount] = {
    {SHELLUI_OPTION_FPS, "FPS", "id_overlay_fps_caption",
     "id_overlay_fps_value", "FPS", kPerformance},
    {SHELLUI_OPTION_CPU_AVERAGE, "Usage", "id_overlay_average_caption",
     "id_overlay_average_value", "CPU Usage", kPerformance},
    {SHELLUI_OPTION_CPU_FREQ, "Freq", "id_overlay_freq_caption",
     "id_overlay_freq_value", "CPU Frequency", kPerformance},
    {SHELLUI_OPTION_THREADS, "Threads", "id_overlay_threads_caption",
     "id_overlay_threads_value", "Thread Count", kPerformance},
    {SHELLUI_OPTION_CPU, "CPU", "id_overlay_cpu_caption",
     "id_overlay_cpu_value", "CPU Temperature", kThermals},
    {SHELLUI_OPTION_SOC, "SOC", "id_overlay_soc_caption",
     "id_overlay_soc_value", "SoC Temperature", kThermals},
    {SHELLUI_OPTION_FAN, "Fan", "id_overlay_fan_caption",
     "id_overlay_fan_value", "Fan Speed", kThermals},
    {SHELLUI_OPTION_RAM, "RAM", "id_overlay_ram_caption",
     "id_overlay_ram_value", "RAM Usage", kMemory},
    {SHELLUI_OPTION_VRAM, "VRAM", "id_overlay_vram_caption",
     "id_overlay_vram_value", "VRAM Usage", kMemory},
    {SHELLUI_OPTION_RUNTIME, "Time", "id_overlay_runtime_caption",
     "id_overlay_runtime_value", "Play Time", kSession},
    {SHELLUI_OPTION_IP, "IP", "id_overlay_ip_caption", "id_overlay_ip_value",
     "IP Address", kSession},
    {SHELLUI_OPTION_FRAME_TIME, "Frame", "id_overlay_frame_caption",
     "id_overlay_frame_value", "Frame Time", kPerformance},
    {SHELLUI_OPTION_FPS_MIN, "Low", "id_overlay_fps_min_caption",
     "id_overlay_fps_min_value", "Lowest FPS", kPerformance},
    {SHELLUI_OPTION_FPS_AVERAGE, "Avg", "id_overlay_fps_avg_caption",
     "id_overlay_fps_avg_value", "Average FPS", kPerformance},
    {SHELLUI_OPTION_UPTIME, "Uptime", "id_overlay_uptime_caption",
     "id_overlay_uptime_value", "Console Uptime", kSession},
};

constexpr const char *kPanelId = "id_overlay_panel";
constexpr const char *kAccentId = "id_overlay_accent";
constexpr const char *kNoReading = "--";

struct TextSize {
  int font;
  float character;
  float row;
};

constexpr TextSize text_sizes[] = {
    {14, 6.5f, 19.0f},
    {18, 8.0f, 24.0f},
    {24, 10.5f, 31.0f},
};

constexpr unsigned kTextSizes = sizeof(text_sizes) / sizeof(text_sizes[0]);

unsigned built_text_size = 1;
constexpr float kCaptionPad = 14.0f;
constexpr float kItemGap = 22.0f;
constexpr float kGroupGap = 7.0f;
constexpr float kPanelPad = 12.0f;
constexpr float kEdge = 8.0f;
constexpr float kMargin = kEdge + kPanelPad;
constexpr float kAccentWidth = 3.0f;
constexpr float kCaptionAlpha = 0.7f;
constexpr float kWidestLabel = 1600.0f;

struct Sample {
  char value[kReadingCount][kReadingSize];
};

Sample latest;
unsigned sample_busy;

uint32_t game_root;
uint32_t game_panel;
uint32_t game_accent;

struct Row {
  uint32_t caption;
  uint32_t value;
  char text[kReadingSize];
};

Row rows[kReadingCount];

constexpr unsigned kSettlePasses = 2;

unsigned settle_passes;

unsigned shown_colors[SHELLUI_COLOR_COUNT];
bool colors_shown;

void forget_widgets(bool remove) {
  for (Row &row : rows) {
    if (remove) {
      remove_widget(&row.caption);
      remove_widget(&row.value);
    } else {
      release_handle(&row.caption);
      release_handle(&row.value);
    }

    row.text[0] = 0;
  }

  if (remove) {
    remove_widget(&game_accent);
    remove_widget(&game_panel);
  } else {
    release_handle(&game_accent);
    release_handle(&game_panel);
  }

  release_handle(&game_root);
  colors_shown = false;
}

bool attach(uint32_t &handle, MonoObject *widget) {
  if (!widget)
    return false;

  handle = keep(widget);
  return widget_append_child(handle_target(game_root), handle_target(handle));
}
}

#ifdef __PROSPERO__

namespace {
void remove_own_widgets(MonoObject *root) {
  for (const OverlayItem &item : overlay_items) {
    remove_named(root, item.caption_id);
    remove_named(root, item.value_id);
  }

  remove_named(root, kPanelId);
  remove_named(root, kAccentId);
}
}

#endif

namespace {
bool build_widgets(MonoObject *root, const OverlaySettings &settings) {
  const unsigned *c = settings.colors;

#ifdef __PROSPERO__
  remove_own_widgets(root);
#endif

  game_root = keep(root);
  built_text_size = settings.text_size < kTextSizes ? settings.text_size : 1;

  const int font = text_sizes[built_text_size].font;

  if (!attach(game_panel,
              create_panel(kPanelId, 0, 0, 0, 0, c[6] / 255.0f, c[7] / 255.0f,
                           c[8] / 255.0f, c[9] / 100.0f)))
    return false;

  if (!attach(game_accent, create_panel(kAccentId, 0, 0, 0, 0, c[0] / 255.0f,
                                        c[1] / 255.0f, c[2] / 255.0f, 1.0f)))
    return false;

  for (size_t i = 0; i < kReadingCount; i++) {
    const OverlayItem &item = overlay_items[i];

    if (!attach(rows[i].caption,
                create_label(item.caption_id, 0, 0, item.caption,
                             create_ui_font(font, 0, 0), 1, 0, c[0] / 255.0f,
                             c[1] / 255.0f, c[2] / 255.0f, kCaptionAlpha)) ||
        !attach(rows[i].value,
                create_label(item.value_id, 0, 0, kNoReading,
                             create_ui_font(font, 0, 0), 0, 0, c[3] / 255.0f,
                             c[4] / 255.0f, c[5] / 255.0f, 1.0f)))
      return false;
  }

  memcpy(shown_colors, c, sizeof(shown_colors));
  colors_shown = true;

  return true;
}

void paint(MonoClass *klass, uint32_t handle, const char *property, float r,
           float g, float b, float a) {
  MonoObject *color =
      handle_target(handle) ? create_ui_color(r, g, b, a) : nullptr;

  if (color)
    Set_Property_Invoke(klass, handle_target(handle), property, color);
}

void apply_colors(const OverlaySettings &settings) {
  const unsigned *c = settings.colors;

  if (colors_shown && !memcmp(c, shown_colors, sizeof(shown_colors)))
    return;

  for (const Row &row : rows) {
    paint(label_class(), row.caption, "TextColor", c[0] / 255.0f, c[1] / 255.0f,
          c[2] / 255.0f, kCaptionAlpha);
    paint(label_class(), row.value, "TextColor", c[3] / 255.0f, c[4] / 255.0f,
          c[5] / 255.0f, 1.0f);
  }

  paint(panel_class(), game_panel, "BackgroundColor", c[6] / 255.0f,
        c[7] / 255.0f, c[8] / 255.0f, c[9] / 100.0f);
  paint(panel_class(), game_accent, "BackgroundColor", c[0] / 255.0f,
        c[1] / 255.0f, c[2] / 255.0f, 1.0f);

  memcpy(shown_colors, c, sizeof(shown_colors));
  colors_shown = true;
}

float label_width(uint32_t handle, const char *text, bool estimate) {
  MonoObject *label = estimate ? nullptr : handle_target(handle);
  float measured =
      label ? Get_Property<float>(label_class(), label, "Width") : 0.0f;

  return measured > 0.0f && measured < kWidestLabel
             ? measured
             : (float)strlen(text) * text_sizes[built_text_size].character;
}

void place(MonoClass *klass, uint32_t handle, float x, float y) {
  MonoObject *widget = handle_target(handle);

  if (!widget)
    return;

  Set_Property(klass, widget, "X", x);
  Set_Property(klass, widget, "Y", y);
}
}

#ifdef __PROSPERO__

void remove_named(MonoObject *root, const char *name) {
  for (int pass = 0; pass < 4; pass++) {
    MonoObject *child =
        Invoke<MonoObject *>(pui_img, widget_class(), root, "FindWidgetByName",
                             mono_string_new(Root_Domain, name));

    if (!child)
      return;

    Invoke<void>(pui_img, widget_class(), child, "RemoveFromParent");
  }
}

#endif

const char *overlay_row_title(unsigned row) {
  return row < kReadingCount ? overlay_items[row].name : "";
}

bool overlay_row_shown(unsigned row, uint64_t options) {
  return row < kReadingCount && (options & overlay_items[row].bit);
}

void overlay_order_rows(unsigned code, unsigned rows[overlay_row_count]) {
  unsigned left[overlay_row_count];
  unsigned weight = 1;

  for (unsigned i = 0; i < overlay_row_count; i++)
    left[i] = i;

  for (unsigned i = 2; i < overlay_row_count; i++)
    weight *= i;

  if (code >= SHELLUI_OVERLAY_ORDERS)
    code = 0;

  for (unsigned i = 0; i < overlay_row_count; i++) {
    unsigned remaining = overlay_row_count - i;
    unsigned pick = code / weight;

    code %= weight;
    rows[i] = left[pick];

    for (unsigned j = pick; j + 1 < remaining; j++)
      left[j] = left[j + 1];

    if (remaining > 1)
      weight /= remaining - 1;
  }
}

unsigned overlay_order_code(const unsigned rows[overlay_row_count]) {
  unsigned code = 0;

  for (unsigned i = 0; i < overlay_row_count; i++) {
    unsigned smaller = 0;

    for (unsigned j = i + 1; j < overlay_row_count; j++)
      smaller += rows[j] < rows[i];

    code = code * (overlay_row_count - i) + smaller;
  }

  return code;
}

namespace {
void display_order(unsigned code, unsigned order[kReadingCount]) {
  unsigned base[overlay_row_count];
  size_t size = 0;

  overlay_order_rows(code, base);

  for (unsigned row : base)
    order[size++] = row;

  for (unsigned extra = kOrderableCount; extra < kReadingCount; ++extra) {
    size_t at = size;

    for (size_t j = size; j > 0; --j) {
      if (overlay_items[order[j - 1]].group == overlay_items[extra].group) {
        at = j;
        break;
      }
    }

    for (size_t j = size; j > at; --j)
      order[j] = order[j - 1];

    order[at] = extra;
    ++size;
  }
}

unsigned fit_text_size(unsigned wanted, uint64_t options, float screen_height) {
  size_t enabled = 0;

  for (const OverlayItem &item : overlay_items)
    if (options & item.bit)
      ++enabled;

  if (wanted >= kTextSizes)
    wanted = 1;

  const float room = screen_height - kMargin * 2.0f;

  for (unsigned size = wanted; size > 0; --size) {
    float needed = enabled * text_sizes[size].row + 3 * kGroupGap;

    if (needed <= room)
      return size;
  }

  return 0;
}
}

void sample_overlay(time_t now) {
  static int last_app = 0;
  static time_t started = 0;

  int app = running_app();

  if (app != last_app) {
    last_app = app;
    started = now;
  }

  uint64_t options = overlay_settings().options;

  if (!(options & SHELLUI_OPTION_GAME))
    return;

  Sample next{};

  for (char *text : next.value)
    snprintf(text, kReadingSize, "%s", kNoReading);

  bool fahrenheit = options & SHELLUI_OPTION_FAHRENHEIT;
  int celsius = 0;

  if ((options & SHELLUI_OPTION_CPU) && cpu_temperature(celsius))
    write_degrees(next.value[kCpu], celsius, fahrenheit);

  if ((options & SHELLUI_OPTION_SOC) && soc_temperature(celsius))
    write_degrees(next.value[kSoc], celsius, fahrenheit);

  unsigned duty = 0;

  if ((options & SHELLUI_OPTION_FAN) && fan_duty(duty)) {
    unsigned percent = duty * 100 / kFanDutyFull;

    snprintf(next.value[kFan], kReadingSize, "%u%%",
             percent > 100 ? 100u : percent);
  }

  write_runtime(next.value[kRuntime],
                app > 0 && now >= started ? (unsigned long)(now - started) : 0);

  if (options & SHELLUI_OPTION_CPU_FREQ) {
    uint32_t hz = (uint32_t)sceKernelGetCpuFrequency();

    if (hz >= 100000000u && hz <= 4000000000u)
      snprintf(next.value[kFrequency], kReadingSize, "%.2f GHz",
               hz / 1000000000.0);
  }

  CpuLoad load{};

  if ((options & (SHELLUI_OPTION_CPU_AVERAGE | SHELLUI_OPTION_THREADS)) &&
      cpu_load(load)) {
    snprintf(next.value[kThreads], kReadingSize, "%d", load.threads);

    if (load.measured)
      snprintf(next.value[kAverage], kReadingSize, "%.0f%%", load.average);
  }

  int vm = 0;

  if (options & (SHELLUI_OPTION_RAM | SHELLUI_OPTION_VRAM))
    vm = game_vm();

  if (options & SHELLUI_OPTION_RAM)
    write_memory(next.value[kRam], vm, 1, overlay_ram_choice(options));

  if (options & SHELLUI_OPTION_VRAM)
    write_memory(next.value[kVram], vm, 2, overlay_vram_choice(options));

  if (options & SHELLUI_OPTION_IP) {
    std::string address = net_text(NET_CTL_INFO_IP_ADDRESS);

    if (!address.empty())
      snprintf(next.value[kIp], kReadingSize, "%s", address.c_str());
  }

  constexpr uint64_t fps_options =
      SHELLUI_OPTION_FPS | SHELLUI_OPTION_FRAME_TIME | SHELLUI_OPTION_FPS_MIN |
      SHELLUI_OPTION_FPS_AVERAGE;

  if (options & fps_options) {
    static int stats_app;
    static double fps_sum;
    static unsigned fps_count;
    static float fps_low;
    static int64_t stats_since;
    static bool stats_reported;

    if (app != stats_app) {
      stats_app = app;
      fps_sum = 0.0;
      fps_count = 0;
      fps_low = 0.0f;
      stats_since = uptime_ms();
      stats_reported = false;
    }

    float fps = 0.0f;
    bool read = fps_reading(app, fps);
    bool measured = read && fps > 0.0f;

    if (app > 0 && !stats_reported) {
      if (measured) {
        stats_reported = true;
        hen_log(INFO, "[FPS] Overlay shows %.1f fps for app %d", fps, app);
      } else if (uptime_ms() - stats_since >= 15000) {
        stats_reported = true;
        hen_log(WARN, "[FPS] Overlay has had no FPS reading for app %d in 15 s",
                app);
      }
    }

    if (measured) {
      fps_sum += fps;
      ++fps_count;

      if (!fps_low || fps < fps_low)
        fps_low = fps;
    }

    if (options & SHELLUI_OPTION_FPS) {
      if (read)
        snprintf(next.value[kFps], kReadingSize, "%.2f", fps);
      else
        snprintf(next.value[kFps], kReadingSize, "%s", fps_placeholder());
    }

    if (measured && (options & SHELLUI_OPTION_FRAME_TIME))
      snprintf(next.value[kFrameTime], kReadingSize, "%.1f ms", 1000.0f / fps);

    if (fps_count && (options & SHELLUI_OPTION_FPS_MIN))
      snprintf(next.value[kFpsMin], kReadingSize, "%.1f", fps_low);

    if (fps_count && (options & SHELLUI_OPTION_FPS_AVERAGE))
      snprintf(next.value[kFpsAverage], kReadingSize, "%.1f",
               fps_sum / fps_count);
  }

  if (options & SHELLUI_OPTION_UPTIME) {
    timespec boot{};

    if (!clock_gettime(CLOCK_MONOTONIC, &boot))
      write_runtime(next.value[kUptime], (unsigned long)boot.tv_sec);
  }

  if (!__atomic_exchange_n(&sample_busy, 1, __ATOMIC_ACQUIRE)) {
    latest = next;
    __atomic_store_n(&sample_busy, 0, __ATOMIC_RELEASE);
  }
}

void remove_game_overlay() {
  if (!game_root)
    return;

  MonoRoot root(scene_root("Game"));

  forget_widgets(root.get() && handle_target(game_root) == root.get());
}

bool game_overlay_settling() {
  if (!settle_passes)
    return false;

  --settle_passes;

  return true;
}

static float layout_safe_area() {
  MonoClass *system = pui_class(pui_root, "UISystem");
  MonoClass *layout = pui_class(pui_root, "LayoutSettings");

  if (!system || !layout)
    return 0.0f;

  MonoRoot settings(
      Get_Property<MonoObject *>(system, nullptr, "LayoutSettings"));

  return settings.get()
             ? Get_Property<float>(layout, settings.get(), "SafeAreaScale")
             : 0.0f;
}

float safe_area_ratio() {
  static float ratio = 1.0f;
  static int64_t next_read;
  const int64_t now = uptime_ms();

  if (now < next_read)
    return ratio;

  next_read = now + 1000;

  const float layout = layout_safe_area();
  SceSystemServiceDisplaySafeAreaInfo info{};
  const int status = sceSystemServiceGetDisplaySafeAreaInfo
                         ? sceSystemServiceGetDisplaySafeAreaInfo(&info)
                         : -1;
  const float system = status == 0 ? info.ratio : 0.0f;
  const float source = layout >= 0.8f && layout <= 1.0f ? layout : system;
  const float read = source >= 0.8f && source <= 1.0f ? source : 1.0f;

  static float seen[3] = {-1.0f, -1.0f, -1.0f};
  const float now_seen[3] = {layout, system, (float)status};

  if (read != ratio || memcmp(seen, now_seen, sizeof(seen))) {
    memcpy(seen, now_seen, sizeof(seen));
    hen_log(INFO,
            "[Overlay] Display area is now %.0f%% of the screen (layout %.3f, "
            "system %.3f status 0x%08x)",
            read * 100.0f, layout, system, status);
  }

  ratio = read;

  return ratio;
}

void update_game_overlay() {
  OverlaySettings settings = overlay_settings();
  uint64_t options = settings.options;

  MonoRoot root(scene_root("Game"));

  if ((options & SHELLUI_OPTION_GAME) && fps_headset(running_app()))
    options &= ~(uint64_t)SHELLUI_OPTION_GAME;

  if (!(options & SHELLUI_OPTION_GAME)) {
    if (game_root)
      forget_widgets(root.get() && handle_target(game_root) == root.get());

    return;
  }

  if (game_root && handle_target(game_root) != root.get())
    forget_widgets(false);

  if (!root.get())
    return;

  float fit_height = Get_Property<float>(widget_class(), root.get(), "Height");

  if (fit_height < 360.0f)
    fit_height = kScreenHeight;

  const float safe = safe_area_ratio();

  fit_height *= safe;

  {
    static float shown[6];
    MonoClass *klass = widget_class();
    const float layer[6] = {
        Get_Property<float>(klass, root.get(), "X"),
        Get_Property<float>(klass, root.get(), "Y"),
        Get_Property<float>(klass, root.get(), "Width"),
        Get_Property<float>(klass, root.get(), "Height"),
        Get_Property<bool>(klass, root.get(), "Visible") ? 1.0f : 0.0f,
        safe};

    if (memcmp(shown, layer, sizeof(layer))) {
      memcpy(shown, layer, sizeof(layer));
      hen_log(INFO,
              "[Overlay] Game layer at %.0f,%.0f size %.0fx%.0f visible %d; "
              "display area %.0f%%",
              layer[0], layer[1], layer[2], layer[3], (int)layer[4],
              layer[5] * 100.0f);
    }
  }

  settings.text_size = fit_text_size(settings.text_size, options, fit_height);

  if (game_root && built_text_size != settings.text_size &&
      settings.text_size < kTextSizes)
    forget_widgets(true);

  bool fresh = !game_root;

  if (fresh && !build_widgets(root.get(), settings)) {
    forget_widgets(true);
    return;
  }

  apply_colors(settings);

  Sample sample{};

  if (__atomic_exchange_n(&sample_busy, 1, __ATOMIC_ACQUIRE))
    return;

  sample = latest;
  __atomic_store_n(&sample_busy, 0, __ATOMIC_RELEASE);

  size_t count = 0;
  float widths[kReadingCount]{};
  float offsets[kReadingCount]{};
  float values[kReadingCount]{};
  float line_width[kReadingCount]{};
  size_t line_of[kReadingCount]{};
  bool shown[kReadingCount]{};
  float total = 0.0f;
  float caption_column = 0.0f;
  float widest_value = 0.0f;
  bool center = options & SHELLUI_OPTION_CENTER;
  bool right = options & SHELLUI_OPTION_RIGHT;

  for (size_t i = 0; i < kReadingCount; i++) {
    bool enabled = options & overlay_items[i].bit;
    MonoObject *caption = handle_target(rows[i].caption);
    MonoObject *value = handle_target(rows[i].value);

    if (!caption || !value)
      continue;

    Set_Property(label_class(), caption, "Visible", enabled);
    Set_Property(label_class(), value, "Visible", enabled);

    if (!enabled)
      continue;

    const char *text = sample.value[i][0] ? sample.value[i] : kNoReading;

    if (strcmp(rows[i].text, text)) {
      set_text(value, text);
      snprintf(rows[i].text, sizeof(rows[i].text), "%s", text);
      settle_passes = kSettlePasses;
    }

    offsets[i] = label_width(rows[i].caption, overlay_items[i].caption, fresh) +
                 kCaptionPad;
    values[i] = label_width(rows[i].value, text, fresh);
    widths[i] = offsets[i] + values[i];

    if (offsets[i] > caption_column)
      caption_column = offsets[i];

    if (values[i] > widest_value)
      widest_value = values[i];

    shown[i] = true;
    count++;
  }

  float screen_width = Get_Property<float>(widget_class(), root.get(), "Width");
  float screen_height =
      Get_Property<float>(widget_class(), root.get(), "Height");

  if (screen_width < 640.0f)
    screen_width = kScreenWidth;

  if (screen_height < 360.0f)
    screen_height = kScreenHeight;

  const float inset_x = screen_width * (1.0f - safe) / 2.0f;
  const float inset_y = screen_height * (1.0f - safe) / 2.0f;

  screen_width -= inset_x * 2.0f;
  screen_height -= inset_y * 2.0f;

  const float room = screen_width - kMargin * 2.0f;
  unsigned order[kReadingCount];
  size_t lines = 0;

  display_order(settings.order, order);

  for (unsigned i : order) {
    if (!shown[i])
      continue;

    if (!lines || line_width[lines - 1] + kItemGap + widths[i] > room)
      line_width[lines++] = widths[i];
    else
      line_width[lines - 1] += kItemGap + widths[i];

    line_of[i] = lines - 1;

    if (line_width[lines - 1] > total)
      total = line_width[lines - 1];
  }

  float width = center ? total : caption_column + widest_value;
  const float row_height = text_sizes[built_text_size].row;
  size_t group_breaks = 0;

  if (!center) {
    bool seen = false;
    Group previous = kPerformance;

    for (unsigned i : order) {
      if (!shown[i])
        continue;

      if (seen && overlay_items[i].group != previous)
        ++group_breaks;

      previous = overlay_items[i].group;
      seen = true;
    }
  }

  float height = (center ? lines : count) * row_height +
                 (center ? 0.0f : group_breaks * kGroupGap);

  float x = center  ? (screen_width - width) / 2.0f
            : right ? screen_width - kMargin - width
                    : kMargin;

  if (x < kMargin)
    x = kMargin;

  float y = (options & SHELLUI_OPTION_BOTTOM) ? screen_height - kMargin - height
                                              : kMargin;

  if (y < kMargin)
    y = kMargin;

  float row_x = x;
  float row_y = y;
  size_t line = 0;
  bool started = false;
  Group previous_group = kPerformance;

  for (unsigned i : order) {
    if (!shown[i])
      continue;

    if (center && (!started || line_of[i] != line)) {
      if (started)
        row_y += row_height;

      line = line_of[i];
      row_x = (screen_width - line_width[line]) / 2.0f;

      if (row_x < kMargin)
        row_x = kMargin;
    }

    if (!center && started && overlay_items[i].group != previous_group)
      row_y += kGroupGap;

    previous_group = overlay_items[i].group;
    started = true;

    float value_x = center ? row_x + offsets[i] : x + width - values[i];

    place(label_class(), rows[i].caption, inset_x + row_x, inset_y + row_y);
    place(label_class(), rows[i].value, inset_x + value_x, inset_y + row_y);

    if (center)
      row_x += widths[i] + kItemGap;
    else
      row_y += row_height;
  }

  if (MonoObject *panel = handle_target(game_panel)) {
    Set_Property(panel_class(), panel, "Visible",
                 count != 0 && (options & SHELLUI_OPTION_BACKGROUND) != 0);
    place(panel_class(), game_panel, inset_x + x - kPanelPad,
          inset_y + y - kPanelPad);
    Set_Property(panel_class(), panel, "Width", width + kPanelPad * 2.0f);
    Set_Property(panel_class(), panel, "Height", height + kPanelPad * 2.0f);
  }

  if (MonoObject *accent = handle_target(game_accent)) {
    Set_Property(panel_class(), accent, "Visible",
                 count != 0 && (options & SHELLUI_OPTION_BACKGROUND) != 0);
    place(panel_class(), game_accent, inset_x + x - kPanelPad,
          inset_y + y - kPanelPad);
    Set_Property(panel_class(), accent, "Width", kAccentWidth);
    Set_Property(panel_class(), accent, "Height", height + kPanelPad * 2.0f);
  }
}

#ifdef __PROSPERO__

void *overlay_thread(void *) {
  while (true) {
    timespec now{};

    clock_gettime(CLOCK_MONOTONIC, &now);
    sample_overlay(now.tv_sec);
    sleep(1);
  }

  return nullptr;
}

#endif
