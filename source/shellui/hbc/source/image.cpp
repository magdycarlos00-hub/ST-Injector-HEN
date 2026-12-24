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
#include "nav_patch.h"
#include "utilities.h"

#ifdef __PROSPERO__
using namespace hbc;

namespace {
constexpr size_t kHbcHeaderSize = 128;

constexpr size_t kHbcFunctionCountOffset = 0x28;
constexpr size_t kHbcStringKindCountOffset = 0x2c;
constexpr size_t kHbcIdentifierCountOffset = 0x30;
constexpr size_t kHbcStringCountOffset = 0x34;
constexpr size_t kHbcOverflowCountOffset = 0x38;
constexpr size_t kHbcStringStorageSizeOffset = 0x3c;
constexpr size_t kHbcArrayBufferSizeOffset = 0x50;
constexpr size_t kHbcKeyBufferSizeOffset = 0x54;

constexpr unsigned char kLiteralShortString = 5;

constexpr std::string_view kNavTitle = HOMEUI_NAV_TITLE;
constexpr std::string_view kNavTitleDonor =
    "AppInstUtilSetDefaultInstallStorageType";

size_t hbc_align(size_t value) { return (value + 3) & ~static_cast<size_t>(3); }
}

namespace hbc {
bool hermes_open(const BufferView &hbc, HermesImage *img) {
  if (hbc.size < kHbcHeaderSize)
    return false;

  *img = {};
  img->data = hbc.data;
  img->size = hbc.size;
  img->functions = read_u32le(hbc.data + kHbcFunctionCountOffset);
  img->strings = read_u32le(hbc.data + kHbcStringCountOffset);

  uint32_t kinds = read_u32le(hbc.data + kHbcStringKindCountOffset);
  uint32_t identifiers = read_u32le(hbc.data + kHbcIdentifierCountOffset);
  uint32_t overflow = read_u32le(hbc.data + kHbcOverflowCountOffset);
  uint32_t storage = read_u32le(hbc.data + kHbcStringStorageSizeOffset);
  uint32_t arrays = read_u32le(hbc.data + kHbcArrayBufferSizeOffset);
  uint32_t keys = read_u32le(hbc.data + kHbcKeyBufferSizeOffset);

  if (!img->functions || !img->strings) {
    hen_log(DEBUG,
            "[RNPS] Hermes header lists %u functions and %u strings in 0x%lx "
            "bytes, not opening it",
            img->functions, img->strings, (unsigned long)hbc.size);
    return false;
  }

  size_t at = hbc_align(kHbcHeaderSize);

  img->function_headers = at;

  at = hbc_align(at +
                 static_cast<size_t>(img->functions) * kHbcFunctionHeaderSize);
  at = hbc_align(at + static_cast<size_t>(kinds) * 4);
  at = hbc_align(at + static_cast<size_t>(identifiers) * 4);
  img->string_table = at;

  at = hbc_align(at + static_cast<size_t>(img->strings) * 4);
  img->overflow_table = at;

  at = hbc_align(at + static_cast<size_t>(overflow) * 8);
  img->string_storage = at;

  at = hbc_align(at + storage);
  img->array_buffer = at;

  at = hbc_align(at + arrays);
  img->key_buffer = at;

  at = hbc_align(at + keys);
  img->value_buffer = at;

  return img->value_buffer <= hbc.size;
}

bool hermes_string(const HermesImage &img, uint32_t id, size_t *offset,
                   size_t *length) {
  if (id >= img.strings)
    return false;

  size_t slot = img.string_table + static_cast<size_t>(id) * 4;

  if (slot + 4 > img.size)
    return false;

  uint32_t packed = read_u32le(img.data + slot);
  size_t at = (packed >> 1) & 0x7FFFFF;
  size_t len = packed >> 24;

  if (packed & 1)
    return false;

  if (len == 0xFF) {
    size_t entry = img.overflow_table + at * 8;

    if (entry + 8 > img.size)
      return false;

    at = read_u32le(img.data + entry);
    len = read_u32le(img.data + entry + 4);
  }

  *offset = img.string_storage + at;
  *length = len;

  return *offset + len <= img.size;
}

bool hermes_find_string(const HermesImage &img, std::string_view text,
                        uint32_t *id) {
  for (uint32_t i = 0; i < img.strings; ++i) {
    size_t offset = 0, length = 0;

    if (!hermes_string(img, i, &offset, &length) || length != text.size())
      continue;

    if (memcmp(img.data + offset, text.data(), length) == 0) {
      *id = i;
      return true;
    }
  }

  return false;
}

bool hermes_empty_string(const HermesImage &img, uint32_t *id) {
  for (uint32_t i = 0; i < img.strings; ++i) {
    size_t offset = 0, length = 0;

    if (hermes_string(img, i, &offset, &length) && !length) {
      *id = i;
      return true;
    }
  }

  return false;
}
}

namespace {
bool hermes_string_span(const HermesImage &img, uint32_t id, size_t *rel,
                        size_t *length) {
  size_t offset = 0;

  if (!hermes_string(img, id, &offset, length))
    return false;

  *rel = offset - img.string_storage;

  return true;
}
}

namespace hbc {
bool hermes_widest_window(const HermesImage &img, uint32_t id, size_t need,
                          size_t *rel) {
  size_t own = 0, len = 0;

  if (!hermes_string_span(img, id, &own, &len) || len < need || len > 0xFF)
    return false;

  bool blocked[0x100] = {};

  for (uint32_t i = 0; i < img.strings; ++i) {
    if (i == id)
      continue;

    size_t other = 0, n = 0;

    if (!hermes_string_span(img, i, &other, &n) || !n)
      continue;

    if (other >= own + len || other + n <= own)
      continue;

    size_t lo = other > own ? other - own : 0;
    size_t hi = other + n < own + len ? other + n - own : len;

    for (size_t k = lo; k < hi && k < len; ++k)
      blocked[k] = true;
  }

  for (size_t start = 0; start + need <= len; ++start) {
    size_t k = 0;

    while (k < need && !blocked[start + k])
      ++k;

    if (k == need) {
      *rel = own + start;
      return true;
    }
  }

  return false;
}

bool string_entry_bytes(const HermesImage &img, uint32_t id, size_t rel,
                        size_t len, unsigned char *out) {
  if (rel >= ((size_t)1 << kHbcStringOffsetBits) || len > 0xFF)
    return false;

  uint32_t old = read_u32le(img.data + img.string_table + (size_t)id * 4);
  uint32_t rebuilt = (old & 1) | ((uint32_t)rel << 1) | ((uint32_t)len << 24);

  for (size_t i = 0; i < 4; ++i)
    out[i] = (unsigned char)(rebuilt >> (i * 8));

  return true;
}

bool utf16_from_utf8(std::string_view text, unsigned char *out, size_t cap,
                     size_t *units) {
  size_t n = 0;

  for (size_t at = 0; at < text.size();) {
    unsigned char lead = (unsigned char)text[at];
    uint32_t point = lead;
    size_t extra = 0;

    if (lead >= 0xF0)
      return false;

    if (lead >= 0xE0) {
      point = lead & 0x0F;
      extra = 2;
    } else if (lead >= 0xC0) {
      point = lead & 0x1F;
      extra = 1;
    } else if (lead >= 0x80)
      return false;

    if (at + extra >= text.size() || n * 2 + 2 > cap)
      return false;

    for (size_t k = 1; k <= extra; ++k) {
      unsigned char tail = (unsigned char)text[at + k];

      if ((tail & 0xC0) != 0x80)
        return false;

      point = (point << 6) | (tail & 0x3F);
    }

    out[n * 2] = (unsigned char)(point & 0xFF);
    out[n * 2 + 1] = (unsigned char)(point >> 8);

    at += extra + 1;
    ++n;
  }

  *units = n;

  return true;
}

bool stage_nav_title(const HermesImage &img, NavTitle *out) {
  if (!hermes_find_string(img, kNavTitleDonor, &out->id) || out->id > 0xFFFF) {
    hen_log(DEBUG, "[HomeUI] Title donor string %s is not in the bundle",
            kNavTitleDonor.data());
    return false;
  }

  if (!utf16_from_utf8(kNavTitle, out->text, sizeof(out->text), &out->units) ||
      !out->units || out->units > 0xFF)
    return false;

  size_t window = 0;

  if (!hermes_widest_window(img, out->id, out->units * 2, &window) ||
      window >= ((size_t)1 << kHbcStringOffsetBits)) {
    hen_log(DEBUG,
            "[HomeUI] Title donor string %u has no free window of %lu bytes",
            out->id, (unsigned long)(out->units * 2));
    return false;
  }

  out->text_at = img.string_storage + window;
  out->entry_at = img.string_table + (size_t)out->id * 4;

  uint32_t packed = 1u | ((uint32_t)window << 1) | ((uint32_t)out->units << 24);

  for (size_t i = 0; i < sizeof(out->entry); ++i)
    out->entry[i] = (unsigned char)(packed >> (i * 8));

  memcpy(out->stock_text, img.data + out->text_at, out->units * 2);
  memcpy(out->stock_entry, img.data + out->entry_at, sizeof(out->stock_entry));

  return true;
}

bool hermes_function_at(const HermesImage &img, size_t addr, size_t *offset,
                        size_t *size) {
  for (uint32_t i = 0; i < img.functions; ++i) {
    size_t at =
        img.function_headers + static_cast<size_t>(i) * kHbcFunctionHeaderSize;

    if (at + kHbcFunctionHeaderSize > img.size)
      continue;

    size_t start = read_u32le(img.data + at) & 0x1FFFFFF;
    size_t len = read_u32le(img.data + at + 4) & 0x7FFF;

    if (start + len > img.size || addr < start || addr >= start + len)
      continue;

    *offset = start;
    *size = len;

    return true;
  }

  return false;
}

bool hermes_literals(const HermesImage &img, size_t base, size_t start,
                     size_t want, HermesLiteral *out) {
  static constexpr size_t kWidths[8] = {0, 0, 0, 8, 4, 2, 1, 4};

  size_t at = base + start;
  size_t done = 0;

  while (done < want) {
    if (at >= img.size)
      return false;

    unsigned char tag = img.data[at++];
    size_t count = tag & 0x0F;

    if (tag & 0x80) {
      if (at >= img.size)
        return false;

      count = (count << 8) | img.data[at++];
    }

    if (!count)
      return false;

    unsigned char kind = static_cast<unsigned char>((tag & 0x70) >> 4);
    size_t width = kWidths[kind];

    for (size_t i = 0; i < count && done < want; ++i) {
      if (at + width > img.size)
        return false;

      HermesLiteral &slot = out[done++];

      slot = {kind, at, width, 0};

      for (size_t b = 0; b < width && b < 4; ++b)
        slot.value |= static_cast<uint32_t>(img.data[at + b]) << (b * 8);

      at += width;
    }
  }

  return true;
}

bool hermes_find_nav_order(const HermesImage &img, uint32_t sacrifice,
                           size_t *offset, size_t *slot) {
  size_t at = img.array_buffer;

  while (at < img.key_buffer) {
    size_t tag_at = at;
    unsigned char tag = img.data[at++];
    size_t count = tag & 0x0F;

    if (tag & 0x80) {
      if (at >= img.key_buffer)
        return false;

      count = (count << 8) | img.data[at++];
    }

    unsigned char kind = static_cast<unsigned char>((tag & 0x70) >> 4);
    static constexpr size_t kWidths[8] = {0, 0, 0, 8, 4, 2, 1, 4};
    size_t width = kWidths[kind];

    if (kind == kLiteralShortString &&
        count * width + (at - tag_at) == kIconOrderSize) {
      for (size_t i = 0; i < count; ++i) {
        if (at + i * 2 + 2 > img.size)
          break;

        if (read_u16le(img.data + at + i * 2) != sacrifice)
          continue;

        *offset = tag_at;
        *slot = at + i * 2 - tag_at;

        return true;
      }
    }

    if (!count)
      continue;

    at += count * width;
  }

  return false;
}
}

#endif
