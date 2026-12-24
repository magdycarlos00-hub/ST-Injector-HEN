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

#define ARRAY_COUNT(arry) sizeof(arry) / sizeof(arry[0])

void ui_notify(const char *text);
MonoObject *show_message_dialog(MonoObject *scene, const char *title,
                                const char *message, const char *button);
int message_dialog_answer(MonoObject *dialog, bool &shown);

std::string Mono_to_String(MonoString *str);
std::string stream_to_string(MonoObject *stream);
std::string get_property_value(MonoObject *element, const char *propertyName);

uint64_t method_address(MonoMethod *method);
uint64_t get_address_of_method(MonoImage *image, const char *name_space,
                               const char *class_name, const char *method,
                               int argc);
uint64_t get_address_of_method(MonoImage *image, MonoClass *klass,
                               const char *method, int argc);
uint64_t find_method_in_image(MonoImage *image, const char *method, int argc,
                              std::string *where);

MonoImage *get_dll_image(const char *dll_file);
MonoClass *pui_class(const char *name_space, const char *klass);
MonoClass *find_method_class(MonoObject *instance, const char *method,
                             int argc);
MonoClass *find_property_class(MonoObject *instance, const char *property);

MonoMethod *find_method(MonoClass *klass, const char *name, int argc);
MonoMethod *property_accessor(MonoClass *klass, const char *name, bool setter);

MonoObject *invoke_managed(MonoMethod *method, void *instance,
                           void **args = nullptr, int *ok = nullptr);
MonoObject *invoke_by_desc(MonoClass *klass, const char *description,
                           void *instance, void *args, int *ok = nullptr);
MonoObject *call_method(MonoObject *instance, const char *name, int argc,
                        void **args = nullptr);

MonoObject *get_instance(MonoClass *klass, const char *instance);
MonoObject *app_singleton(const char *name_space, const char *name);
MonoObject *get_property_object(MonoClass *klass, MonoObject *instance,
                                const char *name);
int set_property_value(MonoObject *instance, const char *name, void *value);
MonoObject *get_field_value(MonoObject *instance, const char *name);

MonoObject *new_object(MonoClass *klass);
MonoObject *new_instance(MonoClass *klass);
MonoObject *new_mono_xml_from_string(std::string xml_doc);

MonoObject *handle_target(uint32_t handle);
void release_handle(uint32_t *handle);
void remove_widget(uint32_t *handle);

class MonoRoot {
  uint32_t handle_;

public:
  explicit MonoRoot(MonoObject *value)
      : handle_(value ? mono_gchandle_new(value, 1) : 0) {}

  ~MonoRoot() {
    if (handle_)
      mono_gchandle_free(handle_);
  }

  MonoRoot(const MonoRoot &) = delete;
  MonoRoot &operator=(const MonoRoot &) = delete;

  MonoObject *get() const {
    return handle_ ? mono_gchandle_get_target(handle_) : nullptr;
  }
};

template <typename T> T MonoResult(MonoObject *value) {
  if constexpr (std::is_void_v<T>)
    return;
  else if constexpr (std::is_pointer_v<T>)
    return reinterpret_cast<T>(value);
  else {
    T result{};

    if (value) {
      MonoClass *klass = mono_object_get_class(value);

      if (mono_class_is_valuetype(klass) &&
          mono_class_value_size(klass, nullptr) == sizeof(T))
        std::memcpy(&result, mono_object_unbox(value), sizeof(T));
    }

    return result;
  }
}

template <typename T> void *MonoArgument(T &value) {
  if constexpr (std::is_pointer_v<T>)
    return const_cast<void *>(static_cast<const void *>(value));
  else
    return &value;
}

template <typename T, typename... Args>
T Call(int *ok, MonoMethod *method, MonoObject *instance, Args... args) {
#ifdef __ORBIS__
  void *values[] = {MonoArgument(args)..., nullptr};

  return MonoResult<T>(invoke_managed(method, instance, values, ok));
#endif
#ifdef __PROSPERO__
  uint64_t thunk = method ? method_address(method) : 0;

  if (ok)
    *ok = thunk != 0;

  if (!thunk)
    return T();

  if (instance)
    return ((T(*)(MonoObject *, Args...))thunk)(instance, args...);

  return ((T(*)(Args...))thunk)(args...);
#endif
}

template <typename T>
T Get_Property(MonoClass *klass, MonoObject *instance, const char *name) {
  return Call<T>(nullptr, property_accessor(klass, name, false), instance);
}

template <typename T>
T Get_Property(MonoImage *image, const char *name_space, const char *class_name,
               MonoObject *instance, const char *name) {
  return Get_Property<T>(
      image ? mono_class_from_name(image, name_space, class_name) : nullptr,
      instance, name);
}

template <typename T>
void Set_Property(MonoClass *klass, MonoObject *instance, const char *name,
                  T value) {
  if (instance)
    Call<void>(nullptr, property_accessor(klass, name, true), instance, value);
}

inline void Set_Property_Invoke(MonoClass *klass, MonoObject *instance,
                                const char *name, MonoObject *value) {
  if (!instance)
    return;

  MonoRoot root(value);

  void *args[] = {value && mono_class_is_valuetype(mono_object_get_class(value))
                      ? mono_object_unbox(value)
                      : value};

  invoke_managed(property_accessor(klass, name, true), instance, args);
}

template <typename T, typename... Args>
T Invoke(MonoImage *, MonoClass *klass, MonoObject *instance, const char *name,
         Args... args) {
  return Call<T>(nullptr, find_method(klass, name, sizeof...(Args)), instance,
                 args...);
}

template <typename... Args>
MonoObject *New_Value(MonoClass *klass, Args... args) {
  MonoRoot object(new_object(klass));

  if (!object.get())
    return nullptr;

  MonoObject *self = mono_class_is_valuetype(klass)
                         ? (MonoObject *)mono_object_unbox(object.get())
                         : object.get();
  int ok = 0;

  Call<void>(&ok, find_method(klass, ".ctor", sizeof...(Args)), self, args...);

  return ok ? object.get() : nullptr;
}

MonoObject *create_ui_color(float r, float g, float b, float a);
MonoObject *create_ui_font(int size, int style, int weight);

MonoObject *create_label(const char *name, float x, float y, const char *text,
                         MonoObject *font, int horzAlign, int vertAlign,
                         float r, float g, float b, float a);
MonoObject *create_label_ui3(const char *name, float x, float y,
                             const char *text, MonoObject *font, float r,
                             float g, float b, float a);
MonoObject *create_info_label(const char *name, const char *text, float x,
                              float y, int size);
MonoObject *create_panel(const char *name, float x, float y, float width,
                         float height, float r, float g, float b, float a);

MonoObject *create_slider(const char *name, float x, float y, float width,
                          int min_value, int max_value, int step, int value);
MonoObject *create_image(const char *name, float x, float y, float width,
                         float height, const char *uri);
float get_slider_value(MonoObject *slider);
float get_slider_live_value(MonoObject *slider);

MonoObject *create_key_guide(const char *name, float x, float y, float width);
bool key_guide_add(MonoObject *guide, int type, const char *title);
int key_guide_count(MonoObject *guide);
void key_guide_show(MonoObject *guide);

void scale_widget(MonoObject *widget, float scale);
bool widget_append_child(MonoObject *widget, MonoObject *child);

int read_pad_buttons_down();
