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

#include "defs.h"
#include "funcs.h"
#include "globals.h"
#include "log.h"
#include "nav_patch.h"
#include "shellui_hooks.h"
#include "system_includes.h"
#include "utilities.h"

#ifdef __PROSPERO__
namespace hbc {

constexpr std::string_view kHermesMagic("\xc6\x1f\xbc\x03\xc1\x03\x19\x1f", 8);

inline constexpr size_t kHbcFileLengthOffset = 0x20;
inline constexpr size_t kHbcFooterSha1Size = 20;

inline constexpr char kHomeUiTitleId[] = HOMEUI_TITLE_ID;

inline constexpr std::string_view kStockNavLinkUri = "Trigger AppError";
inline constexpr std::string_view kNavLinkUri = HOMEUI_NAV_URI;
inline constexpr std::string_view kStockNavIconUri =
    "homeui ApplicationErrorEvent test";
inline constexpr std::string_view kNavIconUri = HOMEUI_NAV_ICON;

static_assert(kNavLinkUri.size() == kStockNavLinkUri.size(),
              "HOMEUI_NAV_URI must be 16 bytes");
static_assert(kNavIconUri.size() == kStockNavIconUri.size(),
              "HOMEUI_NAV_ICON must be 33 bytes");

struct BufferView {
  unsigned char *data;
  size_t size;
};

struct BytePatch {
  const char *name;
  size_t offset;
  const unsigned char *stock;
  const unsigned char *patched;
  size_t size;
  bool stock_located = false;
};

enum class SourceKind { LegacyRnps, PlainJs };

struct SourceFormat {
  SourceKind kind;
  std::string_view prefix;
};

inline constexpr SourceFormat kSourceFormats[] = {
    {SourceKind::LegacyRnps, std::string_view("\xe5\xd1\x0b\xfb", 4)},
    {SourceKind::PlainJs, "/*! For license information"},
};

inline constexpr size_t kIconOrderSize = 9;
inline constexpr size_t kObjectTableValueSize = 2;
inline constexpr size_t kButtonBodySize = 77;

inline constexpr size_t kHbcStringOffsetBits = 23;
inline constexpr size_t kHbcFunctionHeaderSize = 16;

inline constexpr unsigned char kOpNewObjectWithBuffer = 0x01;
inline constexpr unsigned char kOpNewObject = 0x03;
inline constexpr unsigned char kOpGetEnvironment = 0x29;
inline constexpr unsigned char kOpStoreToEnvironment = 0x2a;
inline constexpr unsigned char kOpLoadFromEnvironment = 0x2e;
inline constexpr unsigned char kOpCreateEnvironment = 0x32;
inline constexpr unsigned char kOpGetByIdShort = 0x34;
inline constexpr unsigned char kOpGetById = 0x35;
inline constexpr unsigned char kOpPutById = 0x39;
inline constexpr unsigned char kOpPutNewOwnById = 0x3e;
inline constexpr unsigned char kOpCall1 = 0x4f;
inline constexpr unsigned char kOpCall2 = 0x51;
inline constexpr unsigned char kOpCall3 = 0x52;
inline constexpr unsigned char kOpRet = 0x5a;
inline constexpr unsigned char kOpCreateClosure = 0x62;
inline constexpr unsigned char kOpLoadConstInt = 0x6d;
inline constexpr unsigned char kOpLoadConstString = 0x71;
inline constexpr unsigned char kOpLoadConstUndefined = 0x74;

inline constexpr unsigned char kLiteralLongString = 4;

inline constexpr unsigned char kLiteralByteString = 6;

inline constexpr std::string_view kNavEntryName =
    "ApplicationErrorEventTrigger";
inline constexpr std::string_view kNavErrorSender =
    "sendClientApplicationErrorEvent";
inline constexpr std::string_view kNavPressHook = "useInteractivePress";
inline constexpr std::string_view kNavLinkProp = "link";
inline constexpr std::string_view kNavIconProp = "iconId";
inline constexpr std::string_view kNavTitleProp = "title";
inline constexpr std::string_view kNavSacrificeEntry = "Fps";

inline constexpr size_t kNavTitleMax = 64;

struct NavTitle {
  uint32_t id;
  size_t units;
  size_t text_at;
  size_t entry_at;
  unsigned char text[kNavTitleMax];
  unsigned char stock_text[kNavTitleMax];
  unsigned char entry[4];
  unsigned char stock_entry[4];
};

struct HermesImage {
  const unsigned char *data;
  size_t size;
  uint32_t functions;
  uint32_t strings;
  size_t function_headers;
  size_t string_table;
  size_t overflow_table;
  size_t string_storage;
  size_t array_buffer;
  size_t key_buffer;
  size_t value_buffer;
};

struct HermesLiteral {
  unsigned char kind;
  size_t offset;
  size_t width;
  uint32_t value;
};

inline constexpr unsigned char kOpMov = 0x08;
inline constexpr unsigned char kOpLoadConstTrue = 0x76;
inline constexpr unsigned char kOpLoadConstZero = 0x78;
inline constexpr unsigned char kOpGetByVal = 0x47;
inline constexpr unsigned char kOpPutNewOwnByIdShort = 0x3d;

inline constexpr std::string_view kQmControlLabel = "msgid_playstation_vr";
inline constexpr std::string_view kQmControlIcon = "psvr";
inline constexpr std::string_view kQmVisibleProp = "visible";
inline constexpr std::string_view kQmUriProp = "uri";
inline constexpr std::string_view kQmLeftIconProp = "leftImageUri";

bool find_from(const BufferView &view, std::string_view needle, size_t from,
               size_t *out);

bool find_unique(const BufferView &view, std::string_view needle, size_t *out);

void sha1(const unsigned char *data, size_t size, unsigned char *digest);

bool locate_payload(unsigned char *buffer, size_t size, std::string_view prefix,
                    BufferView *out);

bool apply_patches(const BufferView &view, const BytePatch *patches,
                   size_t count, const char *tag, const char *profile,
                   bool *wrote);

bool patch_source_bundle(const BufferView &payload, SourceKind kind);

bool hermes_open(const BufferView &hbc, HermesImage *img);

bool hermes_string(const HermesImage &img, uint32_t id, size_t *offset,
                   size_t *length);

bool hermes_find_string(const HermesImage &img, std::string_view text,
                        uint32_t *id);

bool hermes_empty_string(const HermesImage &img, uint32_t *id);

bool hermes_widest_window(const HermesImage &img, uint32_t id, size_t need,
                          size_t *rel);

bool string_entry_bytes(const HermesImage &img, uint32_t id, size_t rel,
                        size_t len, unsigned char *out);

bool utf16_from_utf8(std::string_view text, unsigned char *out, size_t cap,
                     size_t *units);

bool stage_nav_title(const HermesImage &img, NavTitle *out);

bool hermes_function_at(const HermesImage &img, size_t addr, size_t *offset,
                        size_t *size);

bool hermes_literals(const HermesImage &img, size_t base, size_t start,
                     size_t want, HermesLiteral *out);

bool hermes_find_nav_order(const HermesImage &img, uint32_t sacrifice,
                           size_t *offset, size_t *slot);

bool patch_hbc_homeui(const BufferView &hbc);

bool patch_hbc_quick_entry(const BufferView &hbc, size_t file_length);

bool patch_hbc_settings(const BufferView &hbc, size_t file_length);

inline const unsigned char *bytes_of(std::string_view s) {
  return reinterpret_cast<const unsigned char *>(s.data());
}

inline bool range_contains(size_t size, size_t offset, size_t len) {
  return offset <= size && len <= size - offset;
}

inline bool bytes_at(const BufferView &view, size_t offset,
                     const unsigned char *expected, size_t len) {
  return range_contains(view.size, offset, len) &&
         memcmp(view.data + offset, expected, len) == 0;
}

inline uint32_t read_u32le(const unsigned char *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}

inline bool finds_homeui_markers(const BufferView &view) {
  size_t at = 0;

  return find_from(view, kHomeUiTitleId, 0, &at) &&
         find_from(view, kNavEntryName, 0, &at) &&
         find_from(view, "pshomeui:navigateToHome", 0, &at);
}

inline bool literal_is_string(unsigned char kind) {
  return kind >= kLiteralLongString && kind <= kLiteralByteString;
}

inline uint16_t read_u16le(const unsigned char *at) {
  return static_cast<uint16_t>(at[0] | (at[1] << 8));
}

inline void reseal_hbc(const BufferView &hbc, size_t file_length) {
  size_t footer = file_length - kHbcFooterSha1Size;
  unsigned char digest[kHbcFooterSha1Size];

  sha1(hbc.data, footer, digest);
  memcpy(hbc.data + footer, digest, sizeof(digest));
}

}

#endif
