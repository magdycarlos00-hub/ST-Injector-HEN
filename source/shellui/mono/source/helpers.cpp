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

#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "utilities.h"

namespace {
MonoObject *version_info() {
#ifdef __ORBIS__
  return app_singleton("Sce.Vsh.ShellUI.AppSystem", Sysinfo);
#endif
#ifdef __PROSPERO__
  MonoAssembly *assembly = mono_domain_assembly_open(Root_Domain, uilib_dll);

  return assembly ? get_instance(
                        mono_class_from_name(mono_assembly_get_image(assembly),
                                             uilib, Sysinfo),
                        "Instance")
                  : nullptr;
#endif
}

uint32_t version_handle;
uint32_t old_version_handle;
}

std::string display_version() {
  MonoRoot info(version_info());

  if (!info.get())
    return {};

  std::string version = get_property_value(info.get(), "DisplayVersion");

  if (!version.compare(0, 4, "HEN "))
    version.erase(0, 4);

  return version;
}

bool set_version_string(const char *text) {
  MonoRoot info(version_info());

  if (!info.get()) {
    hen_log(WARN, "[Version] No system information object to put %s on", text);
    return false;
  }

  if (!version_handle) {
    MonoObject *old = get_property_object(mono_object_get_class(info.get()),
                                          info.get(), "DisplayVersion");

    version_handle = mono_gchandle_new(info.get(), 0);
    old_version_handle = old ? mono_gchandle_new(old, 0) : 0;
  }

  return set_property_value(info.get(), "DisplayVersion",
                            mono_string_new(Root_Domain, text));
}

void restore_version_string() {
  if (version_handle && old_version_handle)
    set_property_value(handle_target(version_handle), "DisplayVersion",
                       handle_target(old_version_handle));

  release_handle(&version_handle);
  release_handle(&old_version_handle);
}
