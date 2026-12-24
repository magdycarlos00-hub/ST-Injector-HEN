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

// Mono/PUI features ported from OSM-Made/Orbis-Toolbox.

#include "config.h"
#include "ipc.h"
#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "nav_patch.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "ui.h"
#include "utilities.h"

#include <cmath>
#include <sys/syscall.h>

#ifdef __ORBIS__

constexpr float kSliderX = 0.0f;
constexpr float kSliderY = 26.0f;
constexpr float kSliderWidth = 560.0f;

constexpr float kSliderValueRise = 34.0f;
constexpr float kSliderBoundDrop = 46.0f;
constexpr float kSliderValueHeight = 30.0f;
constexpr float kSliderBoundHeight = 22.0f;
constexpr int kSliderValueSize = 26;
constexpr int kSliderBoundSize = 18;
constexpr int kAlignLeft = 0;
constexpr int kAlignCenter = 1;
constexpr int kAlignRight = 2;

constexpr int kSliderSettleFrames = 20;

static uint32_t slider_elements[SHELLUI_INTEGER_COUNT];
static uint32_t slider_widgets[SHELLUI_INTEGER_COUNT];
static uint32_t slider_values[SHELLUI_INTEGER_COUNT];
static int slider_seen[SHELLUI_INTEGER_COUNT];
static int slider_settle[SHELLUI_INTEGER_COUNT];
static unsigned slider_stored[SHELLUI_INTEGER_COUNT];

void release_slider_row(unsigned index) {
  release_handle(&slider_widgets[index]);
  release_handle(&slider_elements[index]);
  release_handle(&slider_values[index]);
  slider_settle[index] = 0;
}

static MonoObject *slider_label(MonoObject *slider, const char *id,
                                const char *suffix, float y, float height,
                                int size, int alignment, int value) {
  char name[112], text[16];

  snprintf(name, sizeof(name), "%s_%s", id, suffix);
  snprintf(text, sizeof(text), "%d", value);

  MonoRoot label(create_label(name, 0.0f, y, text, create_ui_font(size, 0, 0),
                              alignment, 0, 1.0f, 1.0f, 1.0f, 1.0f));

  if (!label.get())
    return nullptr;

  MonoClass *klass = mono_object_get_class(label.get());

  Set_Property(klass, label.get(), "FitWidthToText", false);
  Set_Property(klass, label.get(), "FitHeightToText", false);
  Set_Property(klass, label.get(), "Width", kSliderWidth);
  Set_Property(klass, label.get(), "Height", height);

  if (!widget_append_child(slider, label.get()))
    return nullptr;

  return label.get();
}

static void set_slider_label(unsigned index, int value) {
  MonoRoot label(handle_target(slider_values[index]));

  if (!label.get())
    return;

  char text[16];

  snprintf(text, sizeof(text), "%d", value);
  set_property_value(label.get(), "Text", mono_string_new(Root_Domain, text));
}

void create_slider_row(MonoObject *element, unsigned index) {
  const auto &setting = shellui_integer_settings[index];
  unsigned current = shellui_integer_value(index);

  if (current < setting.minimum)
    current = setting.minimum;

  if (current > setting.maximum)
    current = setting.maximum;

  auto *field = mono_class_get_field_from_name(mono_object_get_class(element),
                                               "CustomWidget");

  if (!field)
    return;

  MonoRoot slider(create_slider(setting.id, kSliderX, kSliderY, kSliderWidth,
                                (int)setting.minimum, (int)setting.maximum,
                                (int)setting.step, (int)current));

  if (!slider.get()) {
    hen_log(WARN, "[Slider] Control unavailable on this firmware");
    return;
  }

  mono_field_set_value(element, field, slider.get());
  release_slider_row(index);
  slider_widgets[index] = mono_gchandle_new_weakref(slider.get(), 0);
  slider_elements[index] = mono_gchandle_new_weakref(element, 0);
  slider_seen[index] = (int)current;
  slider_stored[index] = shellui_integer_value(index);

  MonoRoot value(slider_label(slider.get(), setting.id, "value",
                              -kSliderValueRise, kSliderValueHeight,
                              kSliderValueSize, kAlignCenter, (int)current));

  if (value.get())
    slider_values[index] = mono_gchandle_new_weakref(value.get(), 0);
  else
    hen_log(WARN, "[Slider] Value label unavailable");

  slider_label(slider.get(), setting.id, "min", kSliderBoundDrop,
               kSliderBoundHeight, kSliderBoundSize, kAlignLeft,
               (int)setting.minimum);
  slider_label(slider.get(), setting.id, "max", kSliderBoundDrop,
               kSliderBoundHeight, kSliderBoundSize, kAlignRight,
               (int)setting.maximum);
}

void sync_slider_rows() {
  for (unsigned i = 0; i < SHELLUI_INTEGER_COUNT; ++i) {
    MonoRoot widget(handle_target(slider_widgets[i]));
    MonoRoot element(handle_target(slider_elements[i]));

    if (!widget.get() || !element.get()) {
      if (slider_widgets[i] || slider_elements[i])
        release_slider_row(i);

      continue;
    }

    const auto &setting = shellui_integer_settings[i];
    float reading = get_slider_value(widget.get());

    if (!std::isfinite(reading) || reading < (float)setting.minimum ||
        reading > (float)setting.maximum)
      continue;

    int value = (int)reading;

    if (value != slider_seen[i]) {
      slider_seen[i] = value;
      slider_settle[i] = kSliderSettleFrames;
      set_slider_label(i, value);
      continue;
    }

    unsigned stored = shellui_integer_value(i);

    if (slider_settle[i] > 0) {
      if (--slider_settle[i] == 0 && (unsigned)value != stored)
        queue_integer_setting(i, (unsigned)value);

      continue;
    }

    if (stored == slider_stored[i])
      continue;

    slider_stored[i] = stored;

    unsigned shown = stored < setting.minimum   ? setting.minimum
                     : stored > setting.maximum ? setting.maximum
                                                : stored;

    if ((int)shown != value) {
      MonoClass *klass = mono_object_get_class(widget.get());

      Set_Property(klass, widget.get(), "Value", (float)shown);
      Set_Property(klass, widget.get(), "CurrentValue", (float)shown);
      slider_seen[i] = (int)shown;
      set_slider_label(i, (int)shown);
    }

    std::string text;

    if (!toolbox_slider_text(setting.id, text) ||
        get_property_value(element.get(), "SecondTitle") == text)
      continue;

    if (!set_property_value(element.get(), "SecondTitle",
                            mono_string_new(Root_Domain, text.c_str())))
      continue;

    MonoRoot manager(get_property_object(mono_object_get_class(element.get()),
                                         element.get(), "UIManager"));
    MonoRoot id(get_property_object(mono_object_get_class(element.get()),
                                    element.get(), "Id"));
    void *args[] = {id.get()};

    if (manager.get() && id.get())
      call_method(manager.get(), "ResetMenuItem", 1, args);
  }
}

#endif

#ifdef __PROSPERO__

static std::vector<uint32_t> slider_handles;
static std::vector<uint32_t> slider_elements;
static std::vector<int> slider_seen;
static std::vector<int> slider_live;
static std::vector<float> slider_center;
static std::vector<int> slider_written;
static std::vector<int> slider_settle;

struct SliderLabels {
  uint32_t value;
  uint32_t min;
  uint32_t max;
};

static std::vector<SliderLabels> slider_labels;
int slider_row = 0;
bool slider_probed = false;

static int slider_config_value(const SliderSpec &spec) {
  int value = config_integer(spec.config, spec.fallback);

  if (value < spec.min)
    return spec.min;

  if (value > spec.max)
    return spec.max;

  return value;
}

size_t slider_spec_index(const std::string &id) {
  for (size_t i = 0; i < slider_item_count; i++)
    if (id == slider_items[i].id)
      return i;

  return SIZE_MAX;
}

static MonoObject *slider_widget(size_t index) {
  if (index >= slider_handles.size() || !slider_handles[index])
    return nullptr;

  return mono_gchandle_get_target(slider_handles[index]);
}

void track_slider_element(size_t index, MonoObject *element) {
  slider_elements.resize(slider_item_count, 0);

  if (slider_elements[index])
    mono_gchandle_free(slider_elements[index]);

  slider_elements[index] = element ? mono_gchandle_new(element, 1) : 0;
}

void focus_slider(size_t index) {
  MonoObject *widget = slider_widget(index);

  if (!widget) {
    hen_log(FAIL, "[Slider] %s has no widget to focus", slider_items[index].id);
    return;
  }

  MonoClass *widget_class = pui_class(pui_ui3, "Widget");

  if (!widget_class)
    return;

  Set_Property(widget_class, widget, "Focusable", true);
  Invoke<void>(pui_img, widget_class, widget, "SetFocus", true);
}

static void drop_handle(uint32_t *handle) {
  if (!handle || !*handle)
    return;

  if (MonoObject *widget = mono_gchandle_get_target(*handle)) {
    if (MonoClass *klass = find_method_class(widget, "RemoveFromParent", 0))
      Invoke<void>(pui_img, klass, widget, "RemoveFromParent");
  }

  mono_gchandle_free(*handle);
  *handle = 0;
}

static uint32_t make_slider_label(MonoObject *parent, const char *id,
                                  const char *suffix, float x, float y,
                                  int size, const char *text) {
  char name[112];

  snprintf(name, sizeof(name), "%s_%s", id, suffix);

  MonoObject *label = create_label_ui3(
      name, x, y, text, create_ui_font(size, 0, 0), 1.0f, 1.0f, 1.0f, 1.0f);

  if (!label)
    return 0;

  widget_append_child(parent, label);

  return mono_gchandle_new(label, 1);
}

static float centered_x(size_t index, const char *text) {
  if (index >= slider_center.size())
    return 0.0f;

  return slider_center[index] - (float)strlen(text) * kSliderDigitHalf;
}

static void set_slider_label(size_t index, int value) {
  MonoObject *label = index < slider_labels.size() && slider_labels[index].value
                          ? mono_gchandle_get_target(slider_labels[index].value)
                          : nullptr;

  if (!label)
    return;

  MonoClass *klass = find_property_class(label, "Text");

  if (!klass)
    return;

  char text[32];

  snprintf(text, sizeof(text), "%d", value);

  Set_Property(klass, label, "Text", mono_string_new(Root_Domain, text));
  Set_Property(klass, label, "X", centered_x(index, text));
}

static void refresh_slider_row(size_t index, int value) {
  MonoObject *element = index < slider_elements.size() && slider_elements[index]
                            ? mono_gchandle_get_target(slider_elements[index])
                            : nullptr;

  if (!element)
    return;

  set_slider_label(index, value);
}

static void track_slider(size_t index, int value) {
  slider_seen.resize(slider_item_count, -1);
  slider_written.resize(slider_item_count, -1);
  slider_settle.resize(slider_item_count, 0);

  slider_live.resize(slider_item_count, -1);

  slider_seen[index] = value;
  slider_live[index] = value;
  slider_written[index] = value;
  slider_settle[index] = 0;
}

static void save_slider(size_t index) {
  MonoObject *widget = slider_widget(index);

  if (!widget)
    return;

  int value = (int)get_slider_value(widget);

  slider_written.resize(slider_item_count, -1);

  if (slider_written[index] == value)
    return;

  ipc_send(SET_SETTING, {slider_items[index].config, (int32_t)value});

  slider_written[index] = value;
}

void flush_sliders() {
  if (slider_handles.empty())
    return;

  slider_seen.resize(slider_item_count, -1);
  slider_live.resize(slider_item_count, -1);
  slider_center.resize(slider_item_count, 0.0f);
  slider_settle.resize(slider_item_count, 0);
  slider_labels.resize(slider_item_count, SliderLabels{});

  for (size_t i = 0; i < slider_handles.size(); i++) {
    MonoObject *widget = slider_widget(i);

    if (!widget) {
      slider_settle[i] = 0;
      continue;
    }

    int live = (int)get_slider_live_value(widget);
    int value = (int)get_slider_value(widget);

    if (live != slider_live[i]) {
      slider_live[i] = live;
      set_slider_label(i, live);
    }

    if (value != slider_seen[i]) {
      slider_seen[i] = value;
      slider_settle[i] = kSliderSettleFrames;

      continue;
    }

    if (slider_settle[i] > 0 && --slider_settle[i] == 0) {
      save_slider(i);
      refresh_slider_row(i, value);
    }
  }
}

static void drop_slider(size_t index, bool save) {
  if (index < slider_labels.size()) {
    drop_handle(&slider_labels[index].value);
    drop_handle(&slider_labels[index].min);
    drop_handle(&slider_labels[index].max);
  }

  if (index >= slider_handles.size() || !slider_handles[index])
    return;

  if (save)
    save_slider(index);

  if (MonoObject *widget = slider_widget(index)) {
    if (MonoClass *klass = find_method_class(widget, "RemoveFromParent", 0))
      Invoke<void>(pui_img, klass, widget, "RemoveFromParent");
  }

  mono_gchandle_free(slider_handles[index]);
  slider_handles[index] = 0;
}

void save_sliders() {
  slider_handles.resize(slider_item_count, 0);

  for (size_t i = 0; i < slider_handles.size(); i++)
    save_slider(i);
}

void spawn_slider(MonoObject *page, size_t index, int row_index) {
  const SliderSpec &spec = slider_items[index];

  MonoClass *scene_class = find_property_class(page, "RootWidget");

  if (!scene_class) {
    hen_log(FAIL, "[Slider] %s: the page declares no RootWidget", spec.id);
    return;
  }

  MonoObject *root =
      Get_Property<MonoObject *>(scene_class, page, "RootWidget");

  if (!root) {
    hen_log(FAIL, "[Slider] %s: the page has no root widget", spec.id);
    return;
  }

  slider_handles.resize(slider_item_count, 0);
  drop_slider(index, false);

  MonoObject *list = widget_child_at(root, 0);
  MonoObject *container = find_descendant(root, "ItemContainer");

  MonoObject *parent = root;

  float x = kSliderRowRight - kSliderWidth;
  float y = kSliderFirstRowCenter + (float)row_index * kSliderRowPitch -
            kSliderHeight / 2.0f;

  if (list && container) {
    MonoClass *list_class = mono_object_get_class(list);
    float list_width = Get_Property<float>(list_class, list, "Width");

    if (list_width > kSliderWidth && list_width < 4096.0f) {
      float offset = row_offset(spec.id);

      if (offset < 0.0f)
        offset = (float)row_index * kSliderRowPitch;

      parent = container;
      x = list_width - kSliderWidth - kSliderListInset;
      y = kListFirstRowCenter + offset - kSliderHeight / 2.0f;
    }
  }

  if (parent == root && !slider_probed) {
    slider_probed = true;

    hen_log(WARN, "[Slider] %s: no scrolling container on the page", spec.id);
  }

  int value = slider_config_value(spec);

  char name[96];

  snprintf(name, sizeof(name), "%s_widget", spec.id);

  MonoObject *widget = create_slider(name, x, y, kSliderWidth, spec.min,
                                     spec.max, spec.step, value);

  if (!widget) {
    hen_log(ERROR, "[Slider] %s: could not create the widget", spec.id);
    return;
  }

  slider_handles[index] = mono_gchandle_new(widget, 1);

  track_slider(index, value);

  widget_append_child(parent, widget);

  slider_labels.resize(slider_item_count, SliderLabels{});

  char text[32];

  slider_center.resize(slider_item_count, 0.0f);
  slider_center[index] = x + kSliderWidth / 2.0f;

  snprintf(text, sizeof(text), "%d", value);
  slider_labels[index].value =
      make_slider_label(parent, spec.id, "value", centered_x(index, text),
                        y - kSliderValueRise, kSliderValueSize, text);

  snprintf(text, sizeof(text), "%d", spec.min);
  slider_labels[index].min = make_slider_label(
      parent, spec.id, "min", x, y + kSliderBoundDrop, kSliderBoundSize, text);

  snprintf(text, sizeof(text), "%d", spec.max);
  slider_labels[index].max = make_slider_label(
      parent, spec.id, "max",
      x + kSliderWidth - (float)strlen(text) * kSliderBoundDigit,
      y + kSliderBoundDrop, kSliderBoundSize, text);

  if (!slider_labels[index].value)
    hen_log(WARN, "[Slider] %s: no live value label", spec.id);
}

#endif
