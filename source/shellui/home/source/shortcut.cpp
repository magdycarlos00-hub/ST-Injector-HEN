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
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "utilities.h"

#ifdef __ORBIS__

static uint32_t shortcut_handle;

void release_toolbox_shortcut() { release_handle(&shortcut_handle); }

void refresh_toolbox_shortcut() {
  MonoRoot manager(
      app_singleton("Sce.Vsh.ShellUI.TopMenu", "SystemAreaManager"));
  MonoRoot panel(get_field_value(manager.get(), "m_systemAreaPanel"));
  MonoRoot items(get_field_value(panel.get(), "m_systemAreaIconList"));

  if (!items.get())
    return;

  int count = Get_Property<int>(mono_object_get_class(items.get()), items.get(),
                                "Count");

  if (count < 1 || count > 32)
    return;

  for (int i = 0; i < count; ++i) {
    void *index[] = {&i};
    MonoRoot icon(call_method(items.get(), "get_Item", 1, index));

    if (!icon.get() ||
        strcmp(mono_class_get_name(mono_object_get_class(icon.get())),
               "SystemAreaIconPSPlus"))
      continue;

    if (icon.get() == handle_target(shortcut_handle))
      return;

    MonoRoot image(get_field_value(icon.get(), "m_iconImage"));
    MonoRoot label(get_field_value(icon.get(), "m_iconLabel"));

    if (!image.get() || !label.get())
      return;

    MonoRoot uri((MonoObject *)mono_string_new(Root_Domain, LOGO_URI));
    MonoRoot title((MonoObject *)mono_string_new(Root_Domain, TOOLBOX_TITLE));
    MonoClass *klass = mono_class_from_name(
        AppSystem_img, "Sce.Vsh.ShellUI.TopMenu", "TopMenuPlugin");
    void *args[] = {image.get(), uri.get(), uri.get(), nullptr, nullptr};
    int ok = 0;

    invoke_managed(find_method(klass, "SetImageForSystemArea", 5), nullptr,
                   args, &ok);

    if (!ok || !set_property_value(label.get(), "Text", title.get()))
      return;

    release_toolbox_shortcut();
    shortcut_handle = mono_gchandle_new(icon.get(), 0);

    return;
  }
}

#endif
