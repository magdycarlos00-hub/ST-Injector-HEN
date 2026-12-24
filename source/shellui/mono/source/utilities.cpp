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

#include "log.h"
#include "system.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"

#include "shellui_hooks.h"
#include "utilities.h"

namespace {
MonoClass *family_class(const char *name, const char **family = nullptr) {
#ifdef __ORBIS__
  const char *families[] = {pui_ui2, pui_ui3};
#endif
#ifdef __PROSPERO__
  const char *families[] = {pui_ui3, pui_ui2};
#endif

  for (const char *name_space : families) {
    MonoClass *klass = pui_class(name_space, name);

    if (!klass)
      continue;

    if (family)
      *family = name_space;

    return klass;
  }

  return nullptr;
}

void fill_label(MonoClass *klass, MonoObject *label, const char *name, float x,
                float y, const char *text, MonoObject *font, float r, float g,
                float b, float a) {
  Set_Property(klass, label, "Name", mono_string_new(Root_Domain, name));
  Set_Property(klass, label, "Text", mono_string_new(Root_Domain, text));
  Set_Property(klass, label, "X", x);
  Set_Property(klass, label, "Y", y);

  if (font)
    Set_Property_Invoke(klass, label, "Font", font);

  Set_Property_Invoke(klass, label, "TextColor", create_ui_color(r, g, b, a));
  Set_Property(klass, label, "FitWidthToText", true);
  Set_Property(klass, label, "FitHeightToText", true);
  Set_Property(klass, label, "Visible", true);
}

MonoObject *spannable_from_text(const char *text) {
  MonoClass *klass = pui_class(pui_ui3, "SpannableText");

  if (!klass)
    return nullptr;

  return Invoke<MonoObject *>(pui_img, klass, nullptr, "op_Implicit",
                              mono_string_new(Root_Domain, text));
}
}

void ui_notify(const char *text) {
#ifdef __ORBIS__
  notify_line(text);
#endif
#ifdef __PROSPERO__
  notify("%s", text);
#endif
}

MonoObject *show_message_dialog(MonoObject *scene, const char *title,
                                const char *message, const char *button) {
  MonoClass *klass = pui_class(pui_ui2, "MessageDialog");
  MonoMethod *show = find_method(klass, "CreateAndShow", 6);

  if (!show || !scene) {
    hen_log(WARN, "[Dialog] No message dialog on this firmware");
    return nullptr;
  }

  MonoRoot held_scene(scene);
  MonoRoot title_text((MonoObject *)mono_string_new(Root_Domain, title));
  MonoRoot message_text((MonoObject *)mono_string_new(Root_Domain, message));
  MonoRoot button_text((MonoObject *)mono_string_new(Root_Domain, button));

  void *args[] = {title_text.get(),  message_text.get(),
                  button_text.get(), nullptr,
                  nullptr,           held_scene.get()};

  int ok = 0;
  MonoRoot dialog(invoke_managed(show, nullptr, args, &ok));

  if (!ok || !dialog.get()) {
    hen_log(ERROR, "[Dialog] The message dialog would not open");
    return nullptr;
  }

  Set_Property(klass, dialog.get(), "HideOnButtonPressed", true);
  Set_Property(klass, dialog.get(), "NavigationTextEnter",
               mono_string_new(Root_Domain, "Enter"));
  Set_Property(klass, dialog.get(), "NavigationTextBack",
               mono_string_new(Root_Domain, "Back"));

  return dialog.get();
}

int message_dialog_answer(MonoObject *dialog, bool &shown) {
  constexpr int kShowing = 1, kShown = 2, kCancel = 1;

  if (!dialog)
    return 0;

  MonoClass *klass = mono_object_get_class(dialog);
  int state = Get_Property<int>(klass, dialog, "ShowState");

  if (state == kShowing || state == kShown) {
    shown = true;
    return -1;
  }

  if (!shown)
    return -1;

  int result = Get_Property<int>(klass, dialog, "Result");

  return result != kCancel;
}

MonoMethod *find_method(MonoClass *klass, const char *name, int argc) {
  for (; klass; klass = mono_class_get_parent(klass))
    if (MonoMethod *method = mono_class_get_method_from_name(klass, name, argc))
      return method;

  return nullptr;
}

MonoMethod *property_accessor(MonoClass *klass, const char *name, bool setter) {
  for (; klass; klass = mono_class_get_parent(klass))
    if (MonoProperty *property = mono_class_get_property_from_name(klass, name))
      return setter ? mono_property_get_set_method(property)
                    : mono_property_get_get_method(property);

  return nullptr;
}

MonoObject *invoke_managed(MonoMethod *method, void *instance, void **args,
                           int *ok) {
  if (ok)
    *ok = 0;

  if (!method)
    return nullptr;

  MonoObject *exception = nullptr;
  MonoObject *result = mono_runtime_invoke(method, instance, args, &exception);

  if (exception) {
    return nullptr;
  }

  if (ok)
    *ok = 1;

  return result;
}

MonoObject *invoke_by_desc(MonoClass *klass, const char *description,
                           void *instance, void *args, int *ok) {
  if (ok)
    *ok = 0;

  if (!klass || !description)
    return nullptr;

  MonoMethodDesc *desc = mono_method_desc_new(description, 1);

  if (!desc)
    return nullptr;

  MonoMethod *method = mono_method_desc_search_in_class(desc, klass);

  mono_method_desc_free(desc);

  return invoke_managed(method, instance, (void **)args, ok);
}

MonoObject *call_method(MonoObject *instance, const char *name, int argc,
                        void **args) {
  return instance ? invoke_managed(find_method(mono_object_get_class(instance),
                                               name, argc),
                                   instance, args)
                  : nullptr;
}

MonoObject *get_property_object(MonoClass *klass, MonoObject *instance,
                                const char *name) {
  return invoke_managed(property_accessor(klass, name, false), instance);
}

int set_property_value(MonoObject *instance, const char *name, void *value) {
  if (!instance)
    return 0;

  int ok = 0;
  void *args[] = {value};

  invoke_managed(property_accessor(mono_object_get_class(instance), name, true),
                 instance, args, &ok);

  return ok;
}

MonoObject *get_field_value(MonoObject *instance, const char *name) {
  if (!instance)
    return nullptr;

  for (MonoClass *klass = mono_object_get_class(instance); klass;
       klass = mono_class_get_parent(klass))
    if (MonoClassField *field = mono_class_get_field_from_name(klass, name))
      return mono_field_get_value_object(Root_Domain, field, instance);

  return nullptr;
}

MonoObject *get_instance(MonoClass *klass, const char *instance) {
  return get_property_object(klass, nullptr, instance);
}

MonoObject *app_singleton(const char *name_space, const char *name) {
  return AppSystem_img ? get_instance(mono_class_from_name(AppSystem_img,
                                                           name_space, name),
                                      "Instance")
                       : nullptr;
}

std::string Mono_to_String(MonoString *str) {
  if (!str)
    return {};

  char *bytes = mono_string_to_utf8(str);
  std::string result(bytes ? bytes : "");

  mono_free(bytes);

  return result;
}

std::string stream_to_string(MonoObject *stream) {
  MonoRoot root(stream);

  if (!root.get())
    return {};

  MonoClass *klass = mono_object_get_class(root.get());
  MonoClass *reader = find_method_class(root.get(), "Read", 3);
  long length = Get_Property<long>(klass, root.get(), "Length");

  if (!reader || length <= 0 || length > 1024 * 1024)
    return {};

  MonoRoot bytes(
      (MonoObject *)mono_array_new(Root_Domain, mono_get_byte_class(), length));

  if (!bytes.get())
    return {};

  int count = (int)length;
  int got =
      Invoke<int>(pui_img, reader, root.get(), "Read", bytes.get(), 0, count);

  if (got != count)
    return {};

  return std::string(mono_array_addr_with_size((MonoArray *)bytes.get(), 1, 0),
                     count);
}

std::string get_property_value(MonoObject *element, const char *propertyName) {
  return element ? Mono_to_String((MonoString *)get_property_object(
                       mono_object_get_class(element), element, propertyName))
                 : std::string{};
}

MonoImage *get_dll_image(const char *dll_file) {
  if (!Root_Domain || !dll_file)
    return nullptr;

  std::vector<std::string> candidates;

  if (*dll_file == '/') {
    candidates.push_back(dll_file);
#ifdef __ORBIS__
    candidates.push_back(std::string(dll_file) + ".sprx");

    if (!strncmp(dll_file, "/app0/", 6))
      candidates.push_back(std::string("/system_ex/app/NPXS20001/") +
                           (dll_file + 6));

    const size_t length = strlen(dll_file);

    if (length > 8 && !strcmp(dll_file + length - 8, "/app.exe")) {
      candidates.push_back("/app0/libSceVsh_aot.sprx");
      candidates.push_back("/system_ex/app/NPXS20001/libSceVsh_aot.sprx");
    }
#endif
  } else {
#ifdef __ORBIS__
    const char *sandbox = api->sandbox_word ? api->sandbox_word() : nullptr;

    if (sandbox) {
      candidates.push_back("/" + std::string(sandbox) + "/common/lib/" +
                           dll_file);
      candidates.push_back("/" + std::string(sandbox) + "/common_ex/lib/" +
                           dll_file);
    }

    candidates.push_back(std::string("/system/common/lib/") + dll_file);
    candidates.push_back(std::string("/system_ex/common_ex/lib/") + dll_file);
    candidates.push_back(std::string("/app0/psm/Application/") + dll_file);
    candidates.push_back(
        std::string("/system_ex/app/NPXS20001/psm/Application/") + dll_file);
#endif
#ifdef __PROSPERO__
    candidates.push_back(std::string("/system_ex/common_ex/lib/") + dll_file);
#endif
  }

  for (const std::string &path : candidates) {
    MonoAssembly *assembly =
        mono_domain_assembly_open(Root_Domain, path.c_str());

    if (assembly)
      return mono_assembly_get_image(assembly);
  }

#ifdef __ORBIS__
  std::string simple = dll_file;
  const size_t slash = simple.rfind('/');

  if (slash != std::string::npos)
    simple.erase(0, slash + 1);

  for (const char *extension : {".dll", ".exe"}) {
    const size_t length = strlen(extension);

    if (simple.size() > length &&
        !simple.compare(simple.size() - length, length, extension)) {
      simple.erase(simple.size() - length);
      break;
    }
  }

  if (MonoAssembly *assembly =
          mono_domain_assembly_open(Root_Domain, simple.c_str())) {
    return mono_assembly_get_image(assembly);
  }

  hen_log(FAIL,
          "[Mono] No assembly found for %s (sandbox word %s, %zu path(s) "
          "tried, then the name %s)",
          dll_file, api->sandbox_word ? "available" : "missing",
          candidates.size(), simple.c_str());
#endif

  return nullptr;
}

MonoClass *pui_class(const char *name_space, const char *klass) {
  return pui_img ? mono_class_from_name(pui_img, name_space, klass) : nullptr;
}

uint64_t method_address(MonoMethod *method) {
#ifdef __ORBIS__
  return Root_Domain ? (uint64_t)mono_aot_get_method(Root_Domain, method) : 0;
#endif
#ifdef __PROSPERO__
  return (uint64_t)mono_compile_method(method);
#endif
}

uint64_t get_address_of_method(MonoImage *, MonoClass *klass,
                               const char *method, int argc) {
  MonoMethod *found =
      klass ? mono_class_get_method_from_name(klass, method, argc) : nullptr;

  return found ? method_address(found) : 0;
}

uint64_t get_address_of_method(MonoImage *image, const char *name_space,
                               const char *class_name, const char *method,
                               int argc) {
  return get_address_of_method(
      image,
      image ? mono_class_from_name(image, name_space, class_name) : nullptr,
      method, argc);
}

uint64_t find_method_in_image(MonoImage *image, const char *method, int argc,
                              std::string *where) {
  if (!image || !method)
    return 0;

  const void *table = mono_image_get_table_info(image, 2);

  if (!table)
    return 0;

  int rows = mono_table_info_get_rows(table);

  for (int row = 0; row < rows; row++) {
    MonoClass *klass = mono_class_get(image, 0x02000000 | (uint32_t)(row + 1));

    if (!klass)
      continue;

    void *iterator = nullptr;

    while (MonoMethod *candidate = mono_class_get_methods(klass, &iterator)) {
      const char *name = mono_method_get_name(candidate);

      if (!name || strcmp(name, method) != 0)
        continue;

      MonoMethodSignature *signature = mono_method_signature(candidate);

      if (!signature || (int)mono_signature_get_param_count(signature) != argc)
        continue;

      uint64_t address = method_address(candidate);

      if (!address)
        continue;

      if (where) {
        const char *name_space = mono_class_get_namespace(klass);
        const char *class_name = mono_class_get_name(klass);

        *where = std::string(name_space ? name_space : "") + "." +
                 (class_name ? class_name : "?") + "::" + name;
      }

      return address;
    }
  }

  return 0;
}

MonoClass *find_method_class(MonoObject *instance, const char *method,
                             int argc) {
  for (MonoClass *klass = instance ? mono_object_get_class(instance) : nullptr;
       klass; klass = mono_class_get_parent(klass))
    if (mono_class_get_method_from_name(klass, method, argc))
      return klass;

  return nullptr;
}

MonoClass *find_property_class(MonoObject *instance, const char *property) {
  for (MonoClass *klass = instance ? mono_object_get_class(instance) : nullptr;
       klass; klass = mono_class_get_parent(klass))
    if (mono_class_get_property_from_name(klass, property))
      return klass;

  return nullptr;
}

MonoObject *new_object(MonoClass *klass) {
  return klass && Root_Domain ? mono_object_new(Root_Domain, klass) : nullptr;
}

MonoObject *new_instance(MonoClass *klass) {
  MonoRoot object(new_object(klass));

  if (!object.get())
    return nullptr;

  int ok = 0;

  invoke_managed(find_method(klass, ".ctor", 0), object.get(), nullptr, &ok);

  return ok ? object.get() : nullptr;
}

MonoObject *new_mono_xml_from_string(std::string xml_doc) {
  if (!Root_Domain || !MemoryStream_IO)
    return nullptr;

  xml_doc = clean_utf8(xml_doc);

  MonoRoot bytes((MonoObject *)mono_array_new(
      Root_Domain, mono_get_byte_class(), xml_doc.size()));

  if (!bytes.get())
    return nullptr;

  memcpy(mono_array_addr_with_size((MonoArray *)bytes.get(), 1, 0),
         xml_doc.data(), xml_doc.size());

  MonoRoot stream(mono_object_new(Root_Domain, MemoryStream_IO));

  if (!stream.get())
    return nullptr;

  MonoMethodDesc *desc = mono_method_desc_new(":.ctor(byte[])", 1);

  if (!desc)
    return nullptr;

  MonoMethod *ctor = mono_method_desc_search_in_class(desc, MemoryStream_IO);
  void *args[] = {bytes.get()};
  int ok = 0;

  mono_method_desc_free(desc);
  invoke_managed(ctor, stream.get(), args, &ok);

  return ok ? stream.get() : nullptr;
}

MonoObject *handle_target(uint32_t handle) {
  return handle ? mono_gchandle_get_target(handle) : nullptr;
}

void release_handle(uint32_t *handle) {
  if (*handle)
    mono_gchandle_free(*handle);

  *handle = 0;
}

void remove_widget(uint32_t *handle) {
  MonoObject *widget = handle_target(*handle);

  if (MonoClass *klass = find_method_class(widget, "RemoveFromParent", 0))
    Invoke<void>(pui_img, klass, widget, "RemoveFromParent");

  release_handle(handle);
}

MonoObject *create_ui_color(float r, float g, float b, float a) {
  return New_Value(pui_class(pui_root, "UIColor"), r, g, b, a);
}

MonoObject *create_ui_font(int size, int style, int weight) {
  return New_Value(family_class("UIFont"), size, style, weight);
}

MonoObject *create_label(const char *name, float x, float y, const char *text,
                         MonoObject *font, int horzAlign, int vertAlign,
                         float r, float g, float b, float a) {
  MonoRoot font_root(font);
  MonoClass *klass = pui_class(pui_ui2, "Label");
  MonoRoot label(new_instance(klass));

  if (!label.get())
    return nullptr;

  fill_label(klass, label.get(), name, x, y, text, font_root.get(), r, g, b, a);
  Set_Property(klass, label.get(), "HorizontalAlignment", horzAlign);
  Set_Property(klass, label.get(), "VerticalAlignment", vertAlign);

  return label.get();
}

MonoObject *create_label_ui3(const char *name, float x, float y,
                             const char *text, MonoObject *font, float r,
                             float g, float b, float a) {
  MonoRoot font_root(font);
  MonoClass *klass = pui_class(pui_ui3, "Label");
  MonoRoot label(new_instance(klass));

  if (!label.get()) {
    hen_log(FAIL, "[Widget] No usable UI3 Label class in PUI");
    return nullptr;
  }

  fill_label(klass, label.get(), name, x, y, text, font_root.get(), r, g, b, a);

  return label.get();
}

MonoObject *create_info_label(const char *name, const char *text, float x,
                              float y, int size) {
  return create_label(name, x, y, text, create_ui_font(size, 0, 1), 0, 0, 1.0f,
                      1.0f, 1.0f, 1.0f);
}

MonoObject *create_panel(const char *name, float x, float y, float width,
                         float height, float r, float g, float b, float a) {
  MonoClass *klass = pui_class(pui_ui2, "Panel");
  MonoRoot panel(new_instance(klass));

  if (!panel.get()) {
    hen_log(FAIL, "[Widget] No usable Panel class in PUI");
    return nullptr;
  }

  MonoObject *object = panel.get();

  Set_Property(klass, object, "Name", mono_string_new(Root_Domain, name));
  Set_Property(klass, object, "X", x);
  Set_Property(klass, object, "Y", y);
  Set_Property(klass, object, "Width", width);
  Set_Property(klass, object, "Height", height);
  Set_Property_Invoke(klass, object, "BackgroundColor",
                      create_ui_color(r, g, b, a));
  Set_Property(klass, object, "BackgroundVisibility", true);
  Set_Property(klass, object, "BackgroundOpacity", 1.0f);
  Set_Property(klass, object, "BackgroundStyle", 1);

  return panel.get();
}

MonoObject *create_slider(const char *name, float x, float y, float width,
                          int min_value, int max_value, int step, int value) {
  const char *family = "";
  MonoClass *klass = family_class("Slider", &family);
  MonoRoot slider(new_instance(klass));

  if (!slider.get()) {
    hen_log(FAIL, "[Slider] No usable Slider class in PUI");
    return nullptr;
  }

  MonoObject *object = slider.get();

  if (MonoClass *owner = find_method_class(object, "InitializeElements", 0))
    Invoke<void>(pui_img, owner, object, "InitializeElements");

  Set_Property(klass, object, "Name", mono_string_new(Root_Domain, name));
  Set_Property(klass, object, "Width", width);
  Set_Property(klass, object, "Height", 48.0f);
  Set_Property(klass, object, "BarThickness", 6.0f);
  Set_Property(klass, object, "HandleWidth", 28.0f);
  Set_Property(klass, object, "HandleHeight", 28.0f);
  Set_Property(klass, object, "X", x);
  Set_Property(klass, object, "Y", y);
  Set_Property(klass, object, "MinValue", (float)min_value);
  Set_Property(klass, object, "MaxValue", (float)max_value);
  Set_Property(klass, object, "Step", (float)step);
  Set_Property(klass, object, "Visible", true);
  Set_Property(klass, object, "Enabled", true);
  Set_Property(klass, object, "Focusable", true);
  Set_Property(klass, object, "ValueChangeEventEnabled", true);
  Set_Property(klass, object, "Value", (float)value);
  Set_Property(klass, object, "CurrentValue", (float)value);

  return slider.get();
}

MonoObject *create_image(const char *name, float x, float y, float width,
                         float height, const char *uri) {
  const char *family = "";
  MonoClass *klass = family_class("ImageBox", &family);
  MonoRoot image(new_instance(klass));

  if (!image.get()) {
    hen_log(FAIL, "[Image] No usable ImageBox class in PUI");
    return nullptr;
  }

  MonoObject *object = image.get();

  if (MonoClass *owner = find_method_class(object, "InitializeElements", 0))
    Invoke<void>(pui_img, owner, object, "InitializeElements");

  Set_Property(klass, object, "Name", mono_string_new(Root_Domain, name));
  Set_Property(klass, object, "X", x);
  Set_Property(klass, object, "Y", y);
  Set_Property(klass, object, "Width", width);
  Set_Property(klass, object, "Height", height);
  Set_Property(klass, object, "Visible", true);

  MonoRoot path((MonoObject *)mono_string_new(Root_Domain, uri));
  int ok = 0;

#ifdef __ORBIS__
  MonoClass *plugin = mono_class_from_name(
      AppSystem_img, "Sce.Vsh.ShellUI.TopMenu", "TopMenuPlugin");
  MonoMethod *load =
      plugin ? find_method(plugin, "SetImageForSystemArea", 5) : nullptr;
  void *args[] = {object, path.get(), path.get(), nullptr, nullptr};

  if (load)
    invoke_managed(load, nullptr, args, &ok);
#endif
#ifdef __PROSPERO__
  void *args[] = {path.get()};

  if (MonoMethod *load = find_method(klass, "LoadAsync", 1))
    invoke_managed(load, object, args, &ok);
#endif

  if (!ok) {
    hen_log(FAIL, "[Image] %s could not load %s", name, uri);
    return nullptr;
  }

  return image.get();
}

float get_slider_value(MonoObject *slider) {
  return slider ? Get_Property<float>(mono_object_get_class(slider), slider,
                                      "Value")
                : 0.0f;
}

float get_slider_live_value(MonoObject *slider) {
  if (!slider)
    return 0.0f;

  MonoClass *klass = mono_object_get_class(slider);

  if (mono_class_get_property_from_name(klass, "InternalValue"))
    return Get_Property<float>(klass, slider, "InternalValue");

  return Get_Property<float>(klass, slider, "Value");
}

MonoObject *create_key_guide(const char *name, float x, float y, float width) {
  MonoClass *klass = pui_class(pui_ui3, "KeyGuide");
  MonoRoot guide(new_instance(klass));

  if (!guide.get()) {
    hen_log(FAIL, "[Widget] No usable KeyGuide class in PUI");
    return nullptr;
  }

  MonoObject *object = guide.get();

  Set_Property(klass, object, "Name", mono_string_new(Root_Domain, name));
  Set_Property(klass, object, "X", x);
  Set_Property(klass, object, "Y", y);
  Set_Property(klass, object, "MaxWidth", width);
  Set_Property(klass, object, "FitWidthToContent", true);
  Set_Property(klass, object, "FitHeightToContent", true);
  Set_Property(klass, object, "EnableBackground", false);
  Set_Property(klass, object, "AutoHideBehavior", 0);
  Set_Property(klass, object, "Visible", true);

  return guide.get();
}

bool key_guide_add(MonoObject *guide, int type, const char *title) {
  MonoClass *guide_class = find_method_class(guide, "set_Item", 2);
  MonoClass *config_class = pui_class(pui_ui3, "KeyGuideConfig");

  if (!guide_class || !config_class)
    return false;

  MonoRoot guide_root(guide);
  MonoRoot config(new_instance(config_class));
  MonoRoot span(spannable_from_text(title));

  if (!config.get() || !span.get())
    return false;

  Set_Property_Invoke(config_class, config.get(), "Title", span.get());
  Invoke<void>(pui_img, guide_class, guide_root.get(), "set_Item", type,
               config.get());

  return true;
}

int key_guide_count(MonoObject *guide) {
  MonoClass *klass = find_property_class(guide, "Count");

  return klass ? Get_Property<int>(klass, guide, "Count") : -1;
}

void key_guide_show(MonoObject *guide) {
  if (MonoClass *klass = find_method_class(guide, "ShowContentsPermanently", 0))
    Invoke<void>(pui_img, klass, guide, "ShowContentsPermanently");
}

void scale_widget(MonoObject *widget, float scale) {
  MonoClass *node_class = find_property_class(widget, "Transform");

  if (!node_class)
    return;

  MonoRoot widget_root(widget);
  MonoRoot existing(
      Get_Property<MonoObject *>(node_class, widget, "Transform"));
  MonoRoot created(existing.get()
                       ? nullptr
                       : new_instance(pui_class(pui_root, "Transform")));
  MonoObject *transform = existing.get() ? existing.get() : created.get();

  if (!transform)
    return;

  if (created.get())
    Set_Property_Invoke(node_class, widget_root.get(), "Transform",
                        created.get());

  MonoClass *scale_class = find_property_class(transform, "Scale");

  if (!scale_class)
    return;

  float origin[2] = {0.0f, 0.0f};
  float value[3] = {scale, scale, 1.0f};
  void *pivot_args[] = {origin};
  void *scale_args[] = {value};

  invoke_managed(property_accessor(scale_class, "Pivot", true), transform,
                 pivot_args);
  invoke_managed(property_accessor(scale_class, "Scale", true), transform,
                 scale_args);
}

bool widget_append_child(MonoObject *widget, MonoObject *child) {
  if (!widget || !child)
    return false;

  void *args[] = {child};
  int ok = 0;

  invoke_managed(find_method(mono_object_get_class(widget), "AppendChild", 1),
                 widget, args, &ok);

  return ok;
}

int read_pad_buttons_down() {
  static MonoClass *pad_class = nullptr;
  static MonoClass *data_class = nullptr;

  if (!pad_class)
    pad_class = pui_class(pui_root, "UIGamePad");

  if (!pad_class)
    return 0;

  MonoRoot data(Get_Property<MonoObject *>(pad_class, nullptr, "CurrentData"));

  if (!data.get())
    return 0;

  if (!data_class)
    data_class = find_property_class(data.get(), "ButtonsDown");

  if (!data_class)
    return 0;

  return Get_Property<int>(data_class, data.get(), "ButtonsDown");
}
