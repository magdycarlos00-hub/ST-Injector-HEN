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

// Ported from etaHEN's shellui/src/homeui_nav_patch.cpp.

#include "globals.h"
#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "hbc.h"
#include "utilities.h"

#ifdef __PROSPERO__
using namespace hbc;

namespace {
constexpr std::string_view kSettingsRowItemId = "id_debug_settings";
constexpr std::string_view kSettingsRowTestId = "debug-settings";
constexpr std::string_view kSettingsRowLabel = TOOLBOX_TITLE;
constexpr std::string_view kSettingsLabelDonor =
    "viewableImpressionTrophySummaryTileState";
constexpr size_t kSettingsLabelMax = 64;
constexpr std::string_view kSettingsIconDonor =
    "viewableImpressionOriginTracingId";
constexpr std::string_view kSettingsIconKey = "icon";
constexpr std::string_view kSettingsStockScreen = "DebugSettingsScreen";
constexpr std::string_view kSettingsScreen = "DebugSettingsOldScreen";
constexpr std::string_view kVersionProp = "displayVersion";
constexpr std::string_view kVersionDonor = "viewableImpressionUalSourceType";
constexpr size_t kVersionSiteSize = 12;

constexpr size_t kSettingsRequireSize = 11;
constexpr size_t kSettingsRequireReach = 64;
constexpr size_t kSettingsScreenSlot = 4;

static_assert(kNavIconUri.size() == kSettingsIconDonor.size(),
              "the icon donor must match HOMEUI_NAV_ICON");

bool find_settings_row(const HermesImage &img, uint32_t item, uint32_t test,
                       size_t *label) {
  size_t hits = 0, found = 0;

  for (size_t at = img.value_buffer; at + 6 <= img.size; ++at) {
    if (read_u16le(img.data + at) != item ||
        read_u16le(img.data + at + 4) != test)
      continue;

    found = at + 2;

    if (++hits > 1)
      return false;
  }

  if (hits != 1)
    return false;

  *label = found;

  return true;
}

bool find_settings_object(const HermesImage &img, size_t label, uint32_t key,
                          size_t *row, unsigned char *source) {
  if (key > 0xFF || label < 2)
    return false;

  size_t hits = 0;

  for (size_t at = 0; at + 14 <= img.size; ++at) {
    if (img.data[at] != kOpNewObjectWithBuffer ||
        img.data[at + 10] != kOpPutNewOwnByIdShort ||
        img.data[at + 11] != img.data[at + 1] ||
        img.data[at + 13] != (unsigned char)key)
      continue;

    size_t tuple = img.value_buffer + read_u16le(img.data + at + 8);

    if (tuple > label - 2 || label - 2 - tuple > 3)
      continue;

    *row = at;
    *source = img.data[at + 12];

    if (++hits > 1)
      return false;
  }

  return hits == 1;
}

bool find_settings_icon(const HermesImage &img, size_t label, uint32_t key,
                        size_t *require, unsigned char *object,
                        unsigned char *scratch) {
  size_t row = 0;
  unsigned char into = 0;

  if (!find_settings_object(img, label, key, &row, &into))
    return false;

  size_t from = row > kSettingsRequireReach ? row - kSettingsRequireReach : 0;
  size_t hits = 0;

  for (size_t at = from; at + kSettingsRequireSize <= row; ++at) {
    if (img.data[at] != kOpLoadConstInt || img.data[at + 6] != kOpCall2 ||
        img.data[at + 7] != into || img.data[at + 8] != into ||
        img.data[at + 10] != img.data[at + 1])
      continue;

    *require = at;
    *scratch = img.data[at + 1];

    if (++hits > 1)
      return false;
  }

  if (hits != 1)
    return false;

  *object = into;

  return true;
}

bool patch_settings_icon(const BufferView &hbc, const HermesImage &img,
                         bool *wrote) {
  uint32_t path = 0, prop = 0, key = 0;

  if (hermes_find_string(img, kNavIconUri, &path)) {
    return true;
  }

  if (!hermes_find_string(img, kSettingsIconDonor, &path) ||
      !hermes_find_string(img, kQmUriProp, &prop) ||
      !hermes_find_string(img, kSettingsIconKey, &key) || path > 0xFFFF ||
      prop > 0xFFFF)
    return false;

  size_t text = 0, length = 0;

  if (!hermes_string(img, path, &text, &length) ||
      length != kNavIconUri.size()) {
    hen_log(WARN,
            "[Settings] The icon donor is %lu bytes, need %lu, leaving the "
            "icon stock",
            (unsigned long)length, (unsigned long)kNavIconUri.size());
    return false;
  }

  uint32_t item = 0, test = 0;
  size_t label = 0;

  if (!hermes_find_string(img, kSettingsRowItemId, &item) ||
      !hermes_find_string(img, kSettingsRowTestId, &test) ||
      !find_settings_row(img, item, test, &label))
    return false;

  size_t require = 0;
  unsigned char object = 0, scratch = 0;

  if (!find_settings_icon(img, label, key, &require, &object, &scratch)) {
    hen_log(WARN, "[Settings] No unique icon source for the debug row, leaving "
                  "the icon stock");
    return false;
  }

  unsigned char stock_text[40], stock_code[kSettingsRequireSize];
  unsigned char code[kSettingsRequireSize];

  memcpy(stock_text, img.data + text, length);
  memcpy(stock_code, img.data + require, sizeof(stock_code));

  code[0] = kOpNewObject;
  code[1] = object;
  code[2] = kOpLoadConstString;
  code[3] = scratch;
  code[4] = (unsigned char)(path & 0xFF);
  code[5] = (unsigned char)(path >> 8);
  code[6] = kOpPutNewOwnById;
  code[7] = object;
  code[8] = scratch;
  code[9] = (unsigned char)(prop & 0xFF);
  code[10] = (unsigned char)(prop >> 8);

  const BytePatch patches[] = {
      {"icon path text", text, stock_text, bytes_of(kNavIconUri), length},
      {"icon source", require, stock_code, code, sizeof(code)},
  };

  return apply_patches(hbc, patches, std::size(patches), "Settings", "icon",
                       wrote);
}

bool find_settings_screen(const HermesImage &img, size_t row, uint32_t screen,
                          size_t *slot) {
  size_t from = row > kSettingsRequireReach ? row - kSettingsRequireReach : 0;
  size_t hits = 0;

  for (size_t at = from; at + 6 <= row; ++at) {
    if (img.data[at] != kOpGetById ||
        read_u16le(img.data + at + kSettingsScreenSlot) != screen)
      continue;

    *slot = at + kSettingsScreenSlot;

    if (++hits > 1)
      return false;
  }

  return hits == 1;
}

bool patch_settings_target(const BufferView &hbc, const HermesImage &img,
                           bool *wrote) {
  uint32_t stock = 0, ours = 0, key = 0, item = 0, test = 0;
  size_t label = 0;

  if (!hermes_find_string(img, kSettingsStockScreen, &stock) ||
      !hermes_find_string(img, kSettingsScreen, &ours) ||
      !hermes_find_string(img, kSettingsIconKey, &key) ||
      !hermes_find_string(img, kSettingsRowItemId, &item) ||
      !hermes_find_string(img, kSettingsRowTestId, &test) || stock > 0xFFFF ||
      ours > 0xFFFF)
    return false;

  if (!find_settings_row(img, item, test, &label))
    return false;

  size_t row = 0;
  unsigned char source = 0;

  if (!find_settings_object(img, label, key, &row, &source))
    return false;

  size_t slot = 0;

  if (!find_settings_screen(img, row, stock, &slot)) {
    if (find_settings_screen(img, row, ours, &slot)) {
      return true;
    }

    hen_log(WARN, "[Settings] No unique screen reference for the debug row, "
                  "leaving the target stock");
    return false;
  }

  unsigned char stock_slot[2], new_slot[2];

  memcpy(stock_slot, img.data + slot, sizeof(stock_slot));
  new_slot[0] = (unsigned char)(ours & 0xFF);
  new_slot[1] = (unsigned char)(ours >> 8);

  const BytePatch patches[] = {
      {"row target", slot, stock_slot, new_slot, sizeof(stock_slot)},
  };

  return apply_patches(hbc, patches, std::size(patches), "Settings", "target",
                       wrote);
}

bool find_settings_version(const HermesImage &img, uint32_t prop,
                           size_t *site) {
  size_t hits = 0;

  for (size_t at = 0; at + kVersionSiteSize <= img.size; ++at) {
    if (img.data[at] != kOpGetById ||
        read_u16le(img.data + at + kSettingsScreenSlot) != prop ||
        img.data[at + 9] != kOpMov || img.data[at + 10] != img.data[at + 1])
      continue;

    *site = at;

    if (++hits > 1)
      return false;
  }

  return hits == 1;
}

bool patch_settings_version(const BufferView &hbc, const HermesImage &img,
                            bool *wrote) {
  if (system_version_label.empty() || system_version_label.size() > 0xFF)
    return false;

  uint32_t prop = 0, donor = 0;

  if (hermes_find_string(img, system_version_label, &donor)) {
    return true;
  }

  if (!hermes_find_string(img, kVersionProp, &prop) ||
      !hermes_find_string(img, kVersionDonor, &donor) || donor > 0xFFFF)
    return false;

  size_t window = 0;

  if (!hermes_widest_window(img, donor, system_version_label.size(), &window) ||
      window >= ((size_t)1 << kHbcStringOffsetBits)) {
    hen_log(WARN,
            "[Settings] The version donor has no room for %lu bytes, "
            "leaving it stock",
            (unsigned long)system_version_label.size());
    return false;
  }

  size_t site = 0;

  if (!find_settings_version(img, prop, &site)) {
    hen_log(WARN, "[Settings] No unique version read, leaving it stock");
    return false;
  }

  size_t at = img.string_storage + window;
  size_t entry = img.string_table + (size_t)donor * 4;

  uint32_t packed =
      ((uint32_t)window << 1) | ((uint32_t)system_version_label.size() << 24);

  unsigned char stock_text[0x100], stock_entry[4], new_entry[4];
  unsigned char stock_code[kVersionSiteSize], code[kVersionSiteSize];

  memcpy(stock_text, img.data + at, system_version_label.size());
  memcpy(stock_entry, img.data + entry, sizeof(stock_entry));
  memcpy(stock_code, img.data + site, sizeof(stock_code));

  for (size_t i = 0; i < sizeof(new_entry); ++i)
    new_entry[i] = (unsigned char)(packed >> (i * 8));

  for (size_t i = 0; i < kVersionSiteSize; i += 4) {
    code[i] = kOpLoadConstString;
    code[i + 1] = img.data[site + 1];
    code[i + 2] = (unsigned char)(donor & 0xFF);
    code[i + 3] = (unsigned char)(donor >> 8);
  }

  const BytePatch patches[] = {
      {"version text", at, stock_text,
       reinterpret_cast<const unsigned char *>(system_version_label.data()),
       system_version_label.size()},
      {"version entry", entry, stock_entry, new_entry, sizeof(stock_entry)},
      {"version read", site, stock_code, code, sizeof(stock_code)},
  };

  return apply_patches(hbc, patches, std::size(patches), "Settings", "version",
                       wrote);
}

bool patch_settings_label(const BufferView &hbc, const HermesImage &img,
                          bool *wrote) {
  uint32_t donor = 0;

  if (!hermes_find_string(img, kSettingsLabelDonor, &donor))
    return true;

  uint32_t item = 0, test = 0;

  if (!hermes_find_string(img, kSettingsRowItemId, &item) ||
      !hermes_find_string(img, kSettingsRowTestId, &test) || donor > 0xFFFF)
    return false;

  unsigned char text[kSettingsLabelMax];
  size_t units = 0;

  if (!utf16_from_utf8(kSettingsRowLabel, text, sizeof(text), &units) ||
      !units || units > 0xFF)
    return false;

  size_t window = 0;

  if (!hermes_widest_window(img, donor, units * 2, &window) ||
      window >= ((size_t)1 << kHbcStringOffsetBits)) {
    hen_log(WARN,
            "[Settings] The label donor has no room for %lu UTF-16 bytes, "
            "leaving it stock",
            (unsigned long)(units * 2));
    return false;
  }

  size_t label = 0;

  if (!find_settings_row(img, item, test, &label)) {
    hen_log(WARN, "[Settings] No unique debug row in the bundle, leaving it "
                  "stock");
    return false;
  }

  size_t at = img.string_storage + window;
  size_t entry = img.string_table + (size_t)donor * 4;

  uint32_t packed = 1u | ((uint32_t)window << 1) | ((uint32_t)units << 24);

  unsigned char stock_text[kSettingsLabelMax];
  unsigned char stock_entry[4], new_entry[4], stock_slot[2], new_slot[2];

  memcpy(stock_text, img.data + at, units * 2);
  memcpy(stock_entry, img.data + entry, sizeof(stock_entry));
  memcpy(stock_slot, img.data + label, sizeof(stock_slot));

  for (size_t i = 0; i < sizeof(new_entry); ++i)
    new_entry[i] = (unsigned char)(packed >> (i * 8));

  new_slot[0] = (unsigned char)(donor & 0xFF);
  new_slot[1] = (unsigned char)(donor >> 8);

  const BytePatch patches[] = {
      {"row label text", at, stock_text, text, units * 2},
      {"row label entry", entry, stock_entry, new_entry, sizeof(stock_entry)},
      {"row label", label, stock_slot, new_slot, sizeof(stock_slot)},
  };

  apply_patches(hbc, patches, std::size(patches), "Settings", "label", wrote);

  return true;
}
}

namespace hbc {
bool patch_hbc_settings(const BufferView &hbc, size_t file_length) {
  HermesImage img = {};

  if (!hermes_open(hbc, &img))
    return false;

  bool icon_wrote = false, label_wrote = false, target_wrote = false;
  bool version_wrote = false;

  bool icon = patch_settings_icon(hbc, img, &icon_wrote);
  bool target = patch_settings_target(hbc, img, &target_wrote);
  bool label = patch_settings_label(hbc, img, &label_wrote);
  bool version = patch_settings_version(hbc, img, &version_wrote);

  if (!icon && !label && !target && !version)
    return false;

  if (icon_wrote || label_wrote || target_wrote || version_wrote) {
    reseal_hbc(hbc, file_length);
    hen_log(INFO,
            "[Settings] Patched the Settings bundle: icon %d, target %d, "
            "label %d, version %d",
            (int)icon_wrote, (int)target_wrote, (int)label_wrote,
            (int)version_wrote);
  }

  return true;
}
}

#endif
