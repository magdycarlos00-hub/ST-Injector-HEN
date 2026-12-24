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

#include "globals.h"
#include "log.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

#include "defs.h"
#include "funcs.h"

#include "overlay.h"
#include "utilities.h"

#include <time.h>

#ifdef __PROSPERO__
#include <sys/ioctl.h>
#include <sys/statvfs.h>
#endif

namespace {
enum InfoSection { kInfoSection, kNetworkSection, kSystemSection };

enum InfoKind {
  kSoftware,
  kReleaseMode,
  kStorage,
  kTrcCheck,
  kNpDebug,
  kOperationMode,
  kAddress,
  kMacAddress,
  kHostName,
  kSerial,
  kModel,
  kSystemName,
  kHenVersion,
  kInfoCount
};

struct InfoField {
  const char *label;
  InfoSection section;
};

constexpr InfoField info_fields[kInfoCount] = {
    {"System Software", kInfoSection},
    {"Release Check Mode", kInfoSection},
    {"HDD", kInfoSection},
    {"TRC Check Notifications", kInfoSection},
    {"NP Debug", kInfoSection},
    {"Operation Mode", kInfoSection},
    {"IP Address", kNetworkSection},
    {"MAC Address", kNetworkSection},
    {"DHCP Host Name", kNetworkSection},
    {"Serial No", kSystemSection},
    {"Model Name", kSystemSection},
    {"System Name", kSystemSection},
    {NAME_SYM, kSystemSection},
};

std::string device_value(size_t kind, const std::string &native);

std::string info_value(size_t kind, const std::string &native) {
  switch (kind) {
  case kTrcCheck:
    return "Disable";

  case kNpDebug:
    return "Off";

  case kHenVersion:
    return std::string(version_name) + "b" + build_number;

  default:
    return device_value(kind, native);
  }
}

std::vector<std::string> info_rows(int section, const std::string &native) {
  std::vector<std::string> lines;

  for (size_t kind = 0; kind < kInfoCount; kind++) {
    if (section >= 0 && info_fields[kind].section != section)
      continue;

    std::string value = info_value(kind, native);

    if (!value.empty())
      lines.push_back(std::string(info_fields[kind].label) + ": " + value);
  }

  return lines;
}

#ifdef __ORBIS__

constexpr unsigned kStatusFrames = 60;
constexpr unsigned kPanelChildren = 32;

uint32_t area_handle;
uint32_t panel_handle;
uint32_t timer_handle;
bool was_visible;
bool timer_was_running;
unsigned panel_frames;

char status_address[64];
char status_host_name[256];
char status_system_name[65];

struct PanelLabel {
  uint32_t widget;
  uint32_t original;
  uint32_t replacement;
};

PanelLabel info_label;
PanelLabel network_label;
PanelLabel system_label;
PanelLabel model_label;

std::string native_value(const std::string &text, const char *label) {
  std::string prefix = std::string(label) + ':';
  size_t start = text.find(prefix);

  if (start == std::string::npos || (start && text[start - 1] != '\n'))
    return "";

  start += prefix.size();

  size_t end = text.find_first_of("\r\n", start);

  if (end == std::string::npos)
    end = text.size();

  while (start < end && text[start] == ' ')
    start++;

  while (end > start && text[end - 1] == ' ')
    end--;

  return text.substr(start, end - start);
}

std::string device_value(size_t kind, const std::string &native) {
  switch (kind) {
  case kAddress:
    return status_address;

  case kHostName:
    return status_host_name;

  case kSystemName:
    return status_system_name;

  default:
    return native_value(native, info_fields[kind].label);
  }
}

void read_status() {
  snprintf(status_address, sizeof(status_address), "%s",
           net_text(NET_CTL_INFO_IP_ADDRESS).c_str());
  snprintf(status_host_name, sizeof(status_host_name), "%s",
           net_text(NET_CTL_INFO_DHCP_HOSTNAME).c_str());
  snprintf(status_system_name, sizeof(status_system_name), "%s",
           system_name_text().c_str());
}

MonoObject *label_text(MonoObject *widget) {
  return widget ? get_property_object(mono_object_get_class(widget), widget,
                                      "Text")
                : nullptr;
}

void restore_label(PanelLabel &label) {
  MonoObject *widget = handle_target(label.widget);

  if (widget && label.original &&
      label_text(widget) == handle_target(label.replacement))
    set_property_value(widget, "Text", handle_target(label.original));

  release_handle(&label.replacement);
  release_handle(&label.original);
  release_handle(&label.widget);
}

void update_label(PanelLabel &label, InfoSection section, bool refresh,
                  const std::string &extra = "") {
  MonoObject *widget = handle_target(label.widget);
  MonoObject *current = label_text(widget);

  if (!current)
    return;

  MonoObject *replacement = handle_target(label.replacement);

  if (current == replacement && !refresh)
    return;

  if (current != replacement) {
    release_handle(&label.original);
    label.original = mono_gchandle_new(current, 0);
  }

  std::string text;

  for (const std::string &line :
       info_rows(section,
                 Mono_to_String((MonoString *)handle_target(label.original)) +
                     extra)) {
    if (!text.empty())
      text += '\n';

    text += line;
  }

  if (!replacement || Mono_to_String((MonoString *)replacement) != text) {
    MonoRoot next((MonoObject *)mono_string_new(Root_Domain, text.c_str()));

    if (!next.get())
      return;

    release_handle(&label.replacement);
    label.replacement = mono_gchandle_new(next.get(), 0);
  }

  set_property_value(widget, "Text", handle_target(label.replacement));
}

void hide_label(PanelLabel &label) {
  MonoObject *widget = handle_target(label.widget);
  MonoObject *current = label_text(widget);

  if (!current || current == handle_target(label.replacement))
    return;

  release_handle(&label.original);
  label.original = mono_gchandle_new(current, 0);

  if (!label.replacement) {
    MonoRoot empty((MonoObject *)mono_string_new(Root_Domain, ""));

    if (!empty.get())
      return;

    label.replacement = mono_gchandle_new(empty.get(), 0);
  }

  set_property_value(widget, "Text", handle_target(label.replacement));
}

void find_labels(MonoObject *panel) {
  MonoObject *child = get_field_value(panel, "firstChild");

  for (unsigned i = 0; child && i < kPanelChildren; i++) {
    std::string text = Mono_to_String((MonoString *)label_text(child));
    PanelLabel *slot = nullptr;

    if (text.rfind("System Software:", 0) == 0)
      slot = &info_label;
    else if (text.rfind("IP Address:", 0) == 0)
      slot = &network_label;
    else if (text.rfind("Serial No:", 0) == 0)
      slot = &system_label;
    else if (text.rfind("Model Name:", 0) == 0)
      slot = &model_label;

    if (slot && !slot->widget)
      slot->widget = mono_gchandle_new(child, 0);

    MonoObject *next = get_field_value(child, "nextSibling");

    if (next == child)
      break;

    child = next;
  }
}

void style_panel_card(MonoObject *panel, bool visible) {
  if (!panel)
    return;

  MonoClass *klass = mono_object_get_class(panel);

  if (property_accessor(klass, "BackgroundVisibility", true))
    Set_Property(klass, panel, "BackgroundVisibility", visible);

  if (!visible)
    return;

  if (property_accessor(klass, "BackgroundStyle", true))
    Set_Property(klass, panel, "BackgroundStyle", 1);

  if (property_accessor(klass, "BackgroundOpacity", true))
    Set_Property(klass, panel, "BackgroundOpacity", 0.88f);

  if (property_accessor(klass, "BackgroundColor", true)) {
    MonoObject *bg = create_ui_color(0.03f, 0.04f, 0.07f, 0.88f);

    if (bg)
      Set_Property_Invoke(klass, panel, "BackgroundColor", bg);
  }
}

void tint_panel_label(PanelLabel &slot, float r, float g, float b) {
  MonoObject *widget = handle_target(slot.widget);

  if (!widget)
    return;

  MonoClass *klass = mono_object_get_class(widget);

  if (property_accessor(klass, "TextColor", true)) {
    MonoObject *col = create_ui_color(r, g, b, 1.0f);

    if (col)
      Set_Property_Invoke(klass, widget, "TextColor", col);
  }
}

}

#include "shellui_hooks.h"

namespace {
std::string devkit_thermal_line() {
  int cpu = 0, soc = 0;
  bool has_cpu = api->cpu_temperature && !api->cpu_temperature(&cpu);
  bool has_soc = false;

  for (int s = 0; s < 4; ++s) {
    if (api->soc_temperature && !api->soc_temperature(s, &soc)) {
      has_soc = true;
      break;
    }
  }

  uint16_t raw = 0;
  uint64_t chassis = 0;
  bool has_fan = sceKernelGetCurrentFanDuty &&
                 sceKernelGetCurrentFanDuty(&raw, &chassis) == 0;

  if (!has_cpu && !has_soc && !has_fan)
    return "";

  char buf[96]{};
  int pos = 0;

  pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "\n");

  if (has_cpu)
    pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "CPU: %dC", cpu);

  if (has_soc)
    pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "%sSoC: %dC",
                    has_cpu ? "  |  " : "", soc);

  if (has_fan) {
    int pct = (int)((raw * 100u + 512u) / 1024u);

    if (pct > 100)
      pct = 100;

    snprintf(buf + pos, sizeof(buf) - (size_t)pos, "%sFan: %d%%",
             (has_cpu || has_soc) ? "  |  " : "", pct);
  }

  return buf;
}

void show_info_panel() {
  MonoObject *area = app_singleton("Sce.Vsh.ShellUI.TopMenu", "AreaManager");

  if (!area)
    return;

  if (handle_target(area_handle) != area)
    remove_info_panel();

  if (!panel_handle) {
    MonoObject *panel = get_field_value(area, "m_devKitPanel");
    MonoObject *timer = get_field_value(area, "m_updatePanelTimer");

    was_visible = panel && Get_Property<bool>(mono_object_get_class(panel),
                                              panel, "Visible");
    timer_was_running =
        timer &&
        !Get_Property<bool>(mono_object_get_class(timer), timer, "IsStopped");

    if (!panel) {
      int ok = 0;

      invoke_managed(
          find_method(mono_object_get_class(area), "createDevKitPanel", 0),
          area, nullptr, &ok);

      if (!ok)
        return;

      panel = get_field_value(area, "m_devKitPanel");
      timer = get_field_value(area, "m_updatePanelTimer");
    }

    if (!panel)
      return;

    area_handle = mono_gchandle_new(area, 0);
    panel_handle = mono_gchandle_new(panel, 0);

    if (timer) {
      timer_handle = mono_gchandle_new(timer, 0);
      call_method(timer, "Start", 0);
    }

    Set_Property<bool>(mono_object_get_class(panel), panel, "Visible", true);
    style_panel_card(panel, true);
    find_labels(panel);
    tint_panel_label(info_label, 1.0f, 0.84f, 0.0f);
    tint_panel_label(network_label, 0.96f, 0.97f, 0.99f);
    tint_panel_label(system_label, 0.90f, 0.93f, 0.97f);
  }

  bool refresh = (panel_frames++ % kStatusFrames) == 0;

  if (refresh) {
    read_status();

    if (!info_label.widget || !network_label.widget || !system_label.widget) {
      find_labels(handle_target(panel_handle));
      tint_panel_label(info_label, 1.0f, 0.84f, 0.0f);
      tint_panel_label(network_label, 0.96f, 0.97f, 0.99f);
      tint_panel_label(system_label, 0.90f, 0.93f, 0.97f);
    }
  }

  update_label(info_label, kInfoSection, refresh, devkit_thermal_line());
  update_label(network_label, kNetworkSection, refresh);
  hide_label(model_label);
  update_label(system_label, kSystemSection, refresh,
               model_label.original
                   ? "\n" + Mono_to_String((MonoString *)handle_target(
                                model_label.original))
                   : "");
}

void hide_info_panel() {
  remove_info_panel();

  MonoRoot area(app_singleton("Sce.Vsh.ShellUI.TopMenu", "AreaManager"));

  if (!area.get())
    return;

  MonoRoot panel(get_field_value(area.get(), "m_devKitPanel"));
  MonoRoot timer(get_field_value(area.get(), "m_updatePanelTimer"));

  if (timer.get())
    call_method(timer.get(), "Stop", 0);

  if (panel.get()) {
    style_panel_card(panel.get(), false);
    Set_Property<bool>(mono_object_get_class(panel.get()), panel.get(),
                       "Visible", false);
  }
}

#endif

#ifdef __PROSPERO__

constexpr const char *kInfoPanelBackgroundId = "id_info_panel_background";
constexpr size_t kInfoPanelMaxRows = 16;

constexpr int kInfoPanelFontSize = 22;
constexpr float kInfoPanelCharWidth = 11.0f;
constexpr float kInfoPanelSymbolChars = 7.0f;
constexpr float kInfoPanelRowHeight = 28.0f;
constexpr float kInfoPanelPad = 14.0f;
constexpr float kInfoPanelMargin = 32.0f;

size_t info_panel_shown_rows = 0;

MonoObject *info_panel_root() {
  static const char *layer = nullptr;

  if (layer)
    return scene_root(layer);

  for (const char *path : {"TopMenu", "ShellApp", "SystemOverlay", "Game"}) {
    MonoObject *root = scene_root(path);

    if (!root)
      continue;

    layer = path;

    return root;
  }

  hen_log(FAIL, "[InfoPanel] No usable layer");

  return nullptr;
}

const char *info_panel_row_id(size_t index) {
  static char ids[kInfoPanelMaxRows][28];
  static bool built = false;

  if (!built) {
    for (size_t i = 0; i < kInfoPanelMaxRows; i++)
      snprintf(ids[i], sizeof(ids[i]), "id_info_panel_row%lu",
               (unsigned long)i);

    built = true;
  }

  return ids[index];
}

std::string mac_address_text() {
  SceNetCtlInfo info{};

  if (sceNetCtlGetInfo(NET_CTL_INFO_ETHER_ADDR, &info) < 0)
    return "";

  char text[24];

  snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X",
           info.ether_addr[0], info.ether_addr[1], info.ether_addr[2],
           info.ether_addr[3], info.ether_addr[4], info.ether_addr[5]);

  return text;
}

std::string storage_text() {
  struct statvfs st {};

  if (statvfs("/user", &st) != 0)
    return "";

  double total = (double)st.f_blocks * (double)st.f_bsize;
  double available = (double)st.f_bfree * (double)st.f_bsize;

  char text[64];

  snprintf(text, sizeof(text), "%.3fGB / %.3fGB", (total - available) / 1e9,
           total / 1e9);

  return text;
}

std::string hw_serial_text() {
  char buffer[128]{};

  if (sceKernelGetHwSerialNumber(buffer) != 0)
    return "";

  return std::string(buffer, strnlen(buffer, sizeof(buffer)));
}

std::string hw_model_text() {
  char buffer[16]{};

  if (sceKernelGetHwModelName(buffer) != 0)
    return "";

  return std::string(buffer, strnlen(buffer, sizeof(buffer)));
}

std::string release_check_mode_text() {
  if (path_exists("/system/priv/lib/libSceDeci5Dtracep.sprx") ||
      path_exists("/system/priv/lib/libSceDeci5Ttyp.sprx"))
    return "Development";

  return "Release";
}

std::string operation_mode_text() {
  static int (*is_neo_mode)() = nullptr;
  static bool resolved = false;

  if (!resolved) {
    resolved = true;

    is_neo_mode = (int (*)())find_symbol(
        {"libkernel_sys.sprx", "libkernel.sprx", "libkernel_web.sprx"},
        "sceKernelIsNeoMode");

    if (!is_neo_mode)
      hen_log(WARN,
              "[InfoPanel] sceKernelIsNeoMode was not found, using the model "
              "number");
  }

  if (is_neo_mode)
    return is_neo_mode() ? "Neo" : "Base";

  return hw_model_text().rfind("CFI-7", 0) == 0 ? "Neo" : "Base";
}

std::string system_software_text() {
  OrbisKernelSwVersion sw{};

  if (sceKernelGetProsperoSystemSwVersion(&sw) != 0)
    return "";

  return std::string(sw.version_str,
                     strnlen(sw.version_str, sizeof(sw.version_str)));
}

std::string device_value(size_t kind, const std::string &) {
  switch (kind) {
  case kSoftware:
    return system_software_text();

  case kReleaseMode:
    return release_check_mode_text();

  case kStorage:
    return storage_text();

  case kOperationMode:
    return operation_mode_text();

  case kAddress:
    return net_text(NET_CTL_INFO_IP_ADDRESS);

  case kMacAddress:
    return mac_address_text();

  case kHostName:
    return net_text(NET_CTL_INFO_DHCP_HOSTNAME);

  case kSerial:
    return hw_serial_text();

  case kModel:
    return hw_model_text();

  case kSystemName:
    return system_name_text();

  default:
    return "";
  }
}

constexpr int kStockSymbol = 0xEFDD;
constexpr int kPanelSymbol = 0xEEF0;
constexpr std::string_view kStockSymbolText = "\xEE\xBF\x9D";
constexpr std::string_view kPanelSymbolText = "\xEE\xBB\xB0";

bool panel_symbol_ready() {
  static bool tried = false;
  static bool ready = false;

  if (tried)
    return ready;

  tried = true;

  MonoClass *manager_class = pui_class(pui_root, "UIEmojiManager");
  MonoClassField *field =
      manager_class
          ? mono_class_get_field_from_name(manager_class, "internalEmoji")
          : nullptr;
  MonoVTable *vtable =
      manager_class ? mono_class_vtable(Root_Domain, manager_class) : nullptr;
  MonoRoot manager(manager_class ? get_instance(manager_class, "Instance")
                                 : nullptr);

  if (!manager.get() || !field || !vtable) {
    hen_log(WARN, "[InfoPanel] No symbol table to borrow the %s symbol from",
            NAME);
    return false;
  }

  MonoObject *table = nullptr;

  mono_field_static_get_value(vtable, field, &table);

  if (!table) {
    return false;
  }

  MonoRoot table_root(table);
  MonoClass *table_class = mono_object_get_class(table);
  int stock = kStockSymbol;
  void *key[] = {&stock};
  MonoObject *known =
      invoke_managed(find_method(table_class, "ContainsKey", 1), table, key);

  if (!known || !*(bool *)mono_object_unbox(known)) {
    hen_log(WARN, "[InfoPanel] The symbol table has no picture for U+%04X",
            kStockSymbol);
    return false;
  }

  MonoRoot info(
      invoke_managed(find_method(table_class, "get_Item", 1), table, key));
  MonoRoot uri(
      info.get() ? invoke_managed(find_method(mono_object_get_class(info.get()),
                                              "get_Uri", 0),
                                  info.get())
                 : nullptr);

  if (!uri.get()) {
    hen_log(WARN, "[InfoPanel] The U+%04X symbol has no picture address",
            kStockSymbol);
    return false;
  }

  MonoClass *image_class = pui_class(pui_root, "ImageAsset");
  MonoRoot image(new_object(image_class));
  void *source[] = {uri.get()};
  int built = 0, registered = 0;

  if (image.get())
    invoke_by_desc(image_class, ":.ctor(string)", image.get(), source, &built);

  if (built) {
    int spare = kPanelSymbol;
    void *args[] = {&spare, image.get()};

    invoke_managed(find_method(manager_class, "RegisterUnicodeEmoji", 2),
                   manager.get(), args, &registered);
  }

  ready = registered;

  return ready;
}

std::vector<std::string> info_panel_lines() {
  std::vector<std::string> lines = info_rows(-1, "");

  if (lines.size() > kInfoPanelMaxRows)
    lines.resize(kInfoPanelMaxRows);

  if (!panel_symbol_ready())
    return lines;

  for (std::string &line : lines) {
    for (size_t at = line.find(kStockSymbolText); at != std::string::npos;
         at = line.find(kStockSymbolText, at + kPanelSymbolText.size()))
      line.replace(at, kStockSymbolText.size(), kPanelSymbolText);
  }

  return lines;
}

void create_info_panel() {
  MonoObject *root = info_panel_root();

  if (!root)
    return;

  remove_info_panel();

  std::vector<std::string> lines = info_panel_lines();
  size_t count = lines.size();
  float width = 0.0f;

  for (const std::string &line : lines) {
    float chars = (float)line.size();

    if (line.find(kPanelSymbolText) != std::string::npos)
      chars += kInfoPanelSymbolChars - (float)kPanelSymbolText.size();

    float line_width = chars * kInfoPanelCharWidth;

    if (line_width > width)
      width = line_width;
  }

  float x = kScreenWidth - kInfoPanelMargin - width;
  float y =
      kScreenHeight - kInfoPanelMargin - (float)count * kInfoPanelRowHeight;

  OverlaySettings settings = overlay_settings();
  const unsigned *c = settings.colors;

  widget_append_child(
      root,
      create_panel(kInfoPanelBackgroundId, x - kInfoPanelPad, y - kInfoPanelPad,
                   width + kInfoPanelPad * 2.0f,
                   (float)count * kInfoPanelRowHeight + kInfoPanelPad * 2.0f,
                   0.03f, 0.04f, 0.07f,
                   c[9] < 84 ? 0.84f : c[9] / 100.0f));

  for (size_t i = 0; i < count; i++) {
    const bool is_hen_row = (lines[i].find(DISPLAY_NAME) != std::string::npos);
    const float r = 1.0f;
    const float g = is_hen_row ? 0.84f : 1.0f;
    const float b = is_hen_row ? 0.0f : 1.0f;
    widget_append_child(
        root, create_label(info_panel_row_id(i), x,
                           y + (float)i * kInfoPanelRowHeight, lines[i].c_str(),
                           create_ui_font(kInfoPanelFontSize, 0, 0), 0, 0, r, g,
                           b, 1.0f));
  }

  info_panel_shown_rows = count;
}

void refresh_info_panel() {
  MonoObject *root = info_panel_root();

  if (!root)
    return;

  std::vector<std::string> lines = info_panel_lines();

  if (lines.size() != info_panel_shown_rows) {
    create_info_panel();
    return;
  }

  for (size_t i = 0; i < lines.size(); i++) {
    MonoObject *label = Invoke<MonoObject *>(
        pui_img, widget_class(), root, "FindWidgetByName",
        mono_string_new(Root_Domain, info_panel_row_id(i)));

    if (label)
      set_text(label, lines[i].c_str());
  }
}

#endif
}

void remove_info_panel() {
#ifdef __ORBIS__
  restore_label(info_label);
  restore_label(network_label);
  restore_label(system_label);
  restore_label(model_label);

  MonoObject *timer = handle_target(timer_handle);

  if (timer && !timer_was_running)
    call_method(timer, "Stop", 0);

  MonoObject *panel = handle_target(panel_handle);

  if (panel && !was_visible)
    Set_Property<bool>(mono_object_get_class(panel), panel, "Visible", false);

  release_handle(&timer_handle);
  release_handle(&panel_handle);
  release_handle(&area_handle);

  was_visible = timer_was_running = false;
  panel_frames = 0;
#endif
#ifdef __PROSPERO__
  MonoObject *root = info_panel_root();

  if (!root)
    return;

  for (size_t i = 0; i < kInfoPanelMaxRows; i++)
    remove_named(root, info_panel_row_id(i));

  remove_named(root, kInfoPanelBackgroundId);

  info_panel_shown_rows = 0;
#endif
}

void update_info_panel(bool wanted) {
#ifdef __ORBIS__
  if (wanted)
    show_info_panel();
  else
    hide_info_panel();
#endif
#ifdef __PROSPERO__
  static bool started = false;
  static bool shown = false;

  if (!started) {
    started = true;
    remove_info_panel();
  }

  if (wanted != shown) {
    shown = wanted;

    if (wanted)
      create_info_panel();
    else
      remove_info_panel();
  } else if (wanted) {
    refresh_info_panel();
  }
#endif
}
