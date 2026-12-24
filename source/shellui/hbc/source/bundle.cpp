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
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"

#ifdef __PROSPERO__

static int replace_all(unsigned char *buffer, int *buffer_size,
                       int buffer_capacity, const char *target,
                       const char *replacement) {
  size_t target_len = strlen(target);
  size_t replacement_len = strlen(replacement);
  int count = 0;

  if (*buffer_size < (int)target_len)
    return 0;

  for (size_t i = 0; i <= *buffer_size - target_len; i++) {
    if (memcmp(buffer + i, target, target_len) == 0) {
      size_t new_size = *buffer_size + (replacement_len - target_len);

      if (new_size > buffer_capacity)
        return count;

      if (replacement_len != target_len) {
        memmove(buffer + i + replacement_len, buffer + i + target_len,
                *buffer_size - i - target_len);

        *buffer_size = new_size;
      }

      memcpy(buffer + i, replacement, replacement_len);

      i += replacement_len - 1;

      count++;
    }
  }

  return count;
}

void patch_bundle_strings(unsigned char *buffer, int *size_ptr,
                          int actual_size) {
  if (!buffer || !size_ptr)
    return;

  constexpr char row_stock[] =
      "label:\"★Debug Settings\",testID:\"debug-settings\"";
  constexpr char row_label[] =
      "label:\"" TOOLBOX_TITLE "\",testID:\"nx-toolbox\"";

  static_assert(sizeof(row_label) == sizeof(row_stock),
                "the settings row must keep its byte length in the bundle");
  static_assert(sizeof(NAME " Toolbox") <= sizeof("Debug Settings"),
                "the bundle label cannot grow past the string it replaces");
  static_assert(sizeof(RNPS_SICON_NAME) == sizeof("icon_setting"),
                "the sicon name must match the texture id it replaces");

  replace_all(buffer, size_ptr, actual_size, row_stock, row_label);

  replace_all(buffer, size_ptr, actual_size, "Debug Settings", NAME " Toolbox");

  replace_all(buffer, size_ptr, actual_size, "icon_setting", RNPS_SICON_NAME);
}

void dump_rnps_bundle(const unsigned char *bundle, size_t size) {
  static std::atomic<int> count{0};

  mkdir(RNPS_DUMP_DIR, 0777);

  char path[128];

  snprintf(path, sizeof(path), RNPS_DUMP_DIR "bundle_%d_%lx.rnps", ++count,
           (unsigned long)size);

  FILE *f = fopen(path, "wb");

  if (!f) {
    hen_log(ERROR, "[RNPS] Could not create %s (errno %d)", path, errno);
    return;
  }

  fwrite(bundle, 1, size, f);
  fclose(f);
  hen_log(INFO, "[RNPS] Saved the decrypted bundle to %s", path);
}

#endif
