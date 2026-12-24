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

#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "hbc.h"
#include "utilities.h"

#ifdef __PROSPERO__
using namespace hbc;

namespace {
struct NavBodyShape {
  uint8_t jsx_slot;
  uint8_t jsx_string;
  uint8_t component_slot;
  uint8_t default_string;
  uint16_t size_hint;
  uint16_t literal_count;
  uint16_t key_index;
  uint16_t value_index;
  uint16_t press_string;
};

bool read_nav_body(const HermesImage &img, size_t body, uint32_t sender,
                   NavBodyShape *shape) {
  struct Expect {
    size_t at;
    unsigned char op;
  };

  static constexpr Expect kShape[] = {
      {0x00, kOpCreateEnvironment},
      {0x02, kOpGetEnvironment},
      {0x05, kOpLoadFromEnvironment},
      {0x09, kOpGetByIdShort},
      {0x0e, kOpLoadConstUndefined},
      {0x10, kOpCall1},
      {0x14, kOpGetById},
      {0x1a, kOpStoreToEnvironment},
      {0x1e, kOpLoadFromEnvironment},
      {0x22, kOpGetByIdShort},
      {0x27, kOpLoadFromEnvironment},
      {0x2b, kOpGetByIdShort},
      {0x30, kOpNewObjectWithBuffer},
      {0x3a, kOpCreateClosure},
      {0x3f, kOpPutById},
      {0x45, kOpCall3},
      {0x4b, kOpRet},
  };

  for (const Expect &want : kShape)
    if (img.data[body + want.at] != want.op)
      return false;

  if (read_u16le(img.data + body + 0x18) != sender)
    return false;

  shape->jsx_slot = img.data[body + 0x21];
  shape->jsx_string = img.data[body + 0x26];
  shape->component_slot = img.data[body + 0x2a];
  shape->default_string = img.data[body + 0x2f];
  shape->size_hint = read_u16le(img.data + body + 0x32);
  shape->literal_count = read_u16le(img.data + body + 0x34);
  shape->key_index = read_u16le(img.data + body + 0x36);
  shape->value_index = read_u16le(img.data + body + 0x38);
  shape->press_string = read_u16le(img.data + body + 0x43);

  return true;
}

bool find_nav_press_slot(const HermesImage &img, uint32_t hook, uint8_t *slot) {
  for (size_t at = 0; at + 10 <= img.size; ++at) {
    if (img.data[at] != kOpLoadFromEnvironment ||
        img.data[at + 4] != kOpGetById)
      continue;

    if (img.data[at + 6] != img.data[at + 1])
      continue;

    if (read_u16le(img.data + at + 8) != hook)
      continue;

    *slot = img.data[at + 3];

    return true;
  }

  return false;
}

struct HbcWriter {
  unsigned char *data;
  size_t size;
  size_t at;

  void u8(unsigned value) {
    if (at < size)
      data[at++] = static_cast<unsigned char>(value);
  }

  void u16(unsigned value) {
    u8(value & 0xFF);
    u8((value >> 8) & 0xFF);
  }
};

bool derive_nav_body(const NavBodyShape &shape, uint8_t press_slot,
                     uint32_t hook, uint32_t link_uri, uint32_t link_prop,
                     unsigned char *out) {
  HbcWriter w = {out, kButtonBodySize, 0};

  w.u8(kOpGetEnvironment);
  w.u8(0);
  w.u8(0);
  w.u8(kOpLoadFromEnvironment);
  w.u8(1);
  w.u8(0);
  w.u8(press_slot);
  w.u8(kOpGetById);
  w.u8(4);
  w.u8(1);
  w.u8(3);
  w.u16(hook);
  w.u8(kOpNewObject);
  w.u8(1);
  w.u8(kOpLoadConstString);
  w.u8(2);
  w.u16(link_uri);
  w.u8(kOpPutNewOwnById);
  w.u8(1);
  w.u8(2);
  w.u16(link_prop);
  w.u8(kOpLoadConstUndefined);
  w.u8(3);
  w.u8(kOpCall2);
  w.u8(5);
  w.u8(4);
  w.u8(3);
  w.u8(1);
  w.u8(kOpLoadFromEnvironment);
  w.u8(1);
  w.u8(0);
  w.u8(shape.jsx_slot);
  w.u8(kOpGetByIdShort);
  w.u8(2);
  w.u8(1);
  w.u8(2);
  w.u8(shape.jsx_string);
  w.u8(kOpLoadFromEnvironment);
  w.u8(1);
  w.u8(0);
  w.u8(shape.component_slot);
  w.u8(kOpGetByIdShort);
  w.u8(1);
  w.u8(1);
  w.u8(1);
  w.u8(shape.default_string);
  w.u8(kOpNewObjectWithBuffer);
  w.u8(0);
  w.u16(shape.size_hint);
  w.u16(shape.literal_count);
  w.u16(shape.key_index);
  w.u16(shape.value_index);
  w.u8(kOpPutById);
  w.u8(0);
  w.u8(5);
  w.u8(1);
  w.u16(shape.press_string);
  w.u8(kOpCall3);
  w.u8(0);
  w.u8(2);
  w.u8(3);
  w.u8(1);
  w.u8(0);
  w.u8(kOpRet);
  w.u8(0);

  if (w.at > kButtonBodySize || (kButtonBodySize - w.at) % 2)
    return false;

  while (w.at < kButtonBodySize) {
    w.u8(kOpRet);
    w.u8(0);
  }

  return true;
}

bool patch_hbc_homeui_derived(const BufferView &hbc, size_t file_length) {
  HermesImage img = {};

  if (!hermes_open(hbc, &img)) {
    hen_log(WARN, "[HomeUI] Hermes sections do not add up, leaving it stock");
    return false;
  }

  uint32_t sender = 0, entry = 0, hook = 0, link_prop = 0, empty = 0;
  uint32_t link_uri = 0, icon_uri = 0, sacrifice = 0;

  if (!hermes_find_string(img, kNavErrorSender, &sender) ||
      !hermes_find_string(img, kNavEntryName, &entry) ||
      !hermes_find_string(img, kNavPressHook, &hook) ||
      !hermes_find_string(img, kNavLinkProp, &link_prop) ||
      !hermes_find_string(img, kStockNavLinkUri, &link_uri) ||
      !hermes_find_string(img, kStockNavIconUri, &icon_uri) ||
      !hermes_find_string(img, kNavSacrificeEntry, &sacrifice) ||
      !hermes_empty_string(img, &empty)) {
    hen_log(WARN, "[HomeUI] Hermes bundle is missing the strings the top-nav "
                  "button is built from, leaving it stock");
    return false;
  }

  size_t link_at = 0, link_len = 0, icon_at = 0, icon_len = 0;

  if (!hermes_string(img, link_uri, &link_at, &link_len) ||
      !hermes_string(img, icon_uri, &icon_at, &icon_len) ||
      link_len != kNavLinkUri.size() || icon_len != kNavIconUri.size()) {
    hen_log(WARN,
            "[HomeUI] Hermes string slots are %lu/%lu bytes, need %lu/%lu, "
            "leaving it stock",
            (unsigned long)link_len, (unsigned long)icon_len,
            (unsigned long)kNavLinkUri.size(),
            (unsigned long)kNavIconUri.size());
    return false;
  }

  size_t body = 0;
  NavBodyShape shape = {};
  bool located = false;

  for (size_t at = 0; at + 6 <= img.size && !located; ++at) {
    if (img.data[at] != kOpGetById || read_u16le(img.data + at + 4) != sender)
      continue;

    size_t start = 0, len = 0;

    if (!hermes_function_at(img, at, &start, &len) || len != kButtonBodySize)
      continue;

    if (!read_nav_body(img, start, sender, &shape))
      continue;

    body = start;
    located = true;
  }

  if (!located) {
    hen_log(WARN,
            "[HomeUI] No %lu byte AppError button factory in the Hermes "
            "bundle, leaving it stock",
            (unsigned long)kButtonBodySize);
    return false;
  }

  uint8_t press_slot = 0;

  if (!find_nav_press_slot(img, hook, &press_slot)) {
    hen_log(WARN, "[HomeUI] Nothing in the bundle calls %.*s, leaving it stock",
            (int)kNavPressHook.size(), kNavPressHook.data());
    return false;
  }

  HermesLiteral keys[8] = {}, values[8] = {};
  size_t count = shape.literal_count;

  if (count > 8 ||
      !hermes_literals(img, img.key_buffer, shape.key_index, count, keys) ||
      !hermes_literals(img, img.value_buffer, shape.value_index, count,
                       values)) {
    hen_log(ERROR,
            "[HomeUI] Could not read the %lu button props, leaving it "
            "stock",
            (unsigned long)count);
    return false;
  }

  size_t icon_value = 0, title_value = 0;

  for (size_t i = 0; i < count; ++i) {
    if (!literal_is_string(keys[i].kind))
      continue;

    size_t at = 0, len = 0;

    if (!hermes_string(img, keys[i].value, &at, &len))
      continue;

    std::string_view name(reinterpret_cast<const char *>(img.data + at), len);

    if (name == kNavIconProp && values[i].width == kObjectTableValueSize)
      icon_value = values[i].offset;
    else if (name == kNavTitleProp && values[i].width == kObjectTableValueSize)
      title_value = values[i].offset;
  }

  size_t order = 0, order_slot = 0;

  if (!hermes_find_nav_order(img, sacrifice, &order, &order_slot)) {
    hen_log(WARN,
            "[HomeUI] No top-nav order array holding %.*s, leaving it "
            "stock",
            (int)kNavSacrificeEntry.size(), kNavSacrificeEntry.data());
    return false;
  }

  if (!icon_value || !title_value) {
    hen_log(WARN,
            "[HomeUI] The button props have no %.*s/%.*s pair, leaving it "
            "stock",
            (int)kNavIconProp.size(), kNavIconProp.data(),
            (int)kNavTitleProp.size(), kNavTitleProp.data());
    return false;
  }

  unsigned char stock_order[kIconOrderSize], new_order[kIconOrderSize];

  memcpy(stock_order, img.data + order, kIconOrderSize);
  memcpy(new_order, stock_order, kIconOrderSize);
  new_order[order_slot] = static_cast<unsigned char>(entry & 0xFF);
  new_order[order_slot + 1] = static_cast<unsigned char>(entry >> 8);

  unsigned char stock_icon[kObjectTableValueSize],
      new_icon[kObjectTableValueSize];

  memcpy(stock_icon, img.data + icon_value, kObjectTableValueSize);
  new_icon[0] = static_cast<unsigned char>(icon_uri & 0xFF);
  new_icon[1] = static_cast<unsigned char>(icon_uri >> 8);

  NavTitle title = {};
  bool named = stage_nav_title(img, &title);
  uint32_t label = named ? title.id : empty;

  if (!named)
    hen_log(WARN, "[HomeUI] No donor for the button title, leaving it blank");

  unsigned char stock_title[kObjectTableValueSize],
      new_title[kObjectTableValueSize];

  memcpy(stock_title, img.data + title_value, kObjectTableValueSize);
  new_title[0] = static_cast<unsigned char>(label & 0xFF);
  new_title[1] = static_cast<unsigned char>(label >> 8);

  unsigned char stock_body[kButtonBodySize], new_body[kButtonBodySize];

  memcpy(stock_body, img.data + body, kButtonBodySize);

  if (!derive_nav_body(shape, press_slot, hook, link_uri, link_prop,
                       new_body)) {
    hen_log(ERROR, "[HomeUI] Could not lay out the button body, leaving it "
                   "stock");
    return false;
  }

  BytePatch patches[] = {
      {"icon order", order, stock_order, new_order, kIconOrderSize},
      {"icon value", icon_value, stock_icon, new_icon, kObjectTableValueSize},
      {"icon path", icon_at, bytes_of(kStockNavIconUri), bytes_of(kNavIconUri),
       kNavIconUri.size()},
      {"link", link_at, bytes_of(kStockNavLinkUri), bytes_of(kNavLinkUri),
       kNavLinkUri.size()},
      {"title value", title_value, stock_title, new_title,
       kObjectTableValueSize},
      {"button body", body, stock_body, new_body, kButtonBodySize},
      {"title text", title.text_at, title.stock_text, title.text,
       title.units * 2},
      {"title entry", title.entry_at, title.stock_entry, title.entry,
       sizeof(title.entry)},
  };

  size_t edits = std::size(patches) - (named ? 0 : 2);

  bool wrote = false;

  if (!apply_patches(hbc, patches, edits, "HomeUI", "top-nav", &wrote) ||
      !wrote)
    return true;

  reseal_hbc(hbc, file_length);

  hen_log(PASS,
          "[HomeUI] Added the top-nav button to the Hermes bundle (%lu edits)",
          (unsigned long)edits);

  return true;
}
}

namespace hbc {
bool patch_hbc_homeui(const BufferView &hbc) {
  if (!range_contains(hbc.size, kHbcFileLengthOffset, sizeof(uint32_t)))
    return false;

  size_t file_length = read_u32le(hbc.data + kHbcFileLengthOffset);

  if (file_length <= kHbcFooterSha1Size || file_length > hbc.size) {
    hen_log(WARN,
            "[HomeUI] Hermes bundle claims 0x%lx bytes in 0x%lx, "
            "skipping",
            (unsigned long)file_length, (unsigned long)hbc.size);
    return false;
  }

  return patch_hbc_homeui_derived(hbc, file_length);
}
}

#endif
