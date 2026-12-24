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
#include "shellui_hooks.h"
#include "utilities.h"

#ifdef __PROSPERO__
using namespace hbc;

namespace {
constexpr unsigned char kRnpsMagic[] = {'R', 'N', 'P', 'S', 'H', 'E', 'D', 'R'};

constexpr size_t kRnpsPayloadOffsetField = 0x1c;
constexpr size_t kRnpsFallbackPayloadOffset = 0xb20;
}

namespace hbc {
bool find_from(const BufferView &view, std::string_view needle, size_t from,
               size_t *out) {
  if (needle.empty() || needle.size() > view.size)
    return false;

  size_t last = view.size - needle.size();

  for (size_t i = from; i <= last;) {
    const void *hit = memchr(view.data + i, needle[0], last + 1 - i);

    if (!hit)
      return false;

    size_t at = (size_t)((const unsigned char *)hit - view.data);

    if (memcmp(view.data + at, needle.data(), needle.size()) == 0) {
      *out = at;
      return true;
    }

    i = at + 1;
  }

  return false;
}

bool find_unique(const BufferView &view, std::string_view needle, size_t *out) {
  size_t first = 0;

  if (!find_from(view, needle, 0, &first))
    return false;

  size_t second = 0;

  if (find_from(view, needle, first + 1, &second))
    return false;

  *out = first;

  return true;
}
}

namespace {
uint32_t rotl32(uint32_t value, int bits) {
  return value << bits | value >> (32 - bits);
}

void sha1_block(uint32_t state[5], const unsigned char *block) {
  uint32_t w[80];

  for (int i = 0; i < 16; ++i)
    w[i] = (uint32_t)block[i * 4] << 24 | (uint32_t)block[i * 4 + 1] << 16 |
           (uint32_t)block[i * 4 + 2] << 8 | (uint32_t)block[i * 4 + 3];

  for (int i = 16; i < 80; ++i)
    w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

  uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];

  for (int i = 0; i < 80; ++i) {
    uint32_t f, k;

    if (i < 20) {
      f = (b & c) | (~b & d);
      k = 0x5a827999;
    } else if (i < 40) {
      f = b ^ c ^ d;
      k = 0x6ed9eba1;
    } else if (i < 60) {
      f = (b & c) | (b & d) | (c & d);
      k = 0x8f1bbcdc;
    } else {
      f = b ^ c ^ d;
      k = 0xca62c1d6;
    }

    uint32_t t = rotl32(a, 5) + f + e + k + w[i];

    e = d;
    d = c;
    c = rotl32(b, 30);
    b = a;
    a = t;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
}
}

namespace hbc {
void sha1(const unsigned char *data, size_t size, unsigned char *digest) {
  uint32_t state[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476,
                       0xc3d2e1f0};

  size_t whole = size - size % 64;

  for (size_t i = 0; i < whole; i += 64)
    sha1_block(state, data + i);

  unsigned char tail[128] = {};
  size_t left = size - whole;

  memcpy(tail, data + whole, left);
  tail[left] = 0x80;

  size_t tail_size = left < 56 ? 64 : 128;
  uint64_t bits = (uint64_t)size * 8;

  for (int i = 0; i < 8; ++i)
    tail[tail_size - 1 - i] = (unsigned char)(bits >> (i * 8));

  for (size_t i = 0; i < tail_size; i += 64)
    sha1_block(state, tail + i);

  for (int i = 0; i < 20; ++i)
    digest[i] = (unsigned char)(state[i / 4] >> (24 - i % 4 * 8));
}

bool locate_payload(unsigned char *buffer, size_t size, std::string_view prefix,
                    BufferView *out) {
  auto payload_at = [&](size_t offset) {
    if (!range_contains(size, offset, prefix.size()) ||
        memcmp(buffer + offset, prefix.data(), prefix.size()) != 0)
      return false;

    *out = {buffer + offset, size - offset};
    return true;
  };

  if (payload_at(0))
    return true;

  if (size < sizeof(kRnpsMagic) ||
      memcmp(buffer, kRnpsMagic, sizeof(kRnpsMagic)) != 0)
    return false;

  size_t declared = 0;

  if (range_contains(size, kRnpsPayloadOffsetField, sizeof(uint32_t)))
    declared = read_u32le(buffer + kRnpsPayloadOffsetField);

  if (declared > 0 && declared < size && payload_at(declared))
    return true;

  return declared != kRnpsFallbackPayloadOffset &&
         payload_at(kRnpsFallbackPayloadOffset);
}
}

namespace {
enum class PatchState { Stock, Patched, Unknown };

PatchState patch_state(const BufferView &view, const BytePatch &patch) {
  if (bytes_at(view, patch.offset, patch.patched, patch.size))
    return PatchState::Patched;

  if (patch.stock_located)
    return range_contains(view.size, patch.offset, patch.size)
               ? PatchState::Stock
               : PatchState::Unknown;

  if (bytes_at(view, patch.offset, patch.stock, patch.size))
    return PatchState::Stock;

  return PatchState::Unknown;
}
}

namespace hbc {
bool apply_patches(const BufferView &view, const BytePatch *patches,
                   size_t count, const char *tag, const char *profile,
                   bool *wrote) {
  *wrote = false;

  for (size_t i = 0; i < count; ++i) {
    PatchState state = patch_state(view, patches[i]);

    if (state == PatchState::Unknown) {
      hen_log(WARN,
              "[%s] %s: %s at +0x%lx is not stock, leaving the bundle "
              "alone",
              tag, profile, patches[i].name, (unsigned long)patches[i].offset);
      return false;
    }

    if (state == PatchState::Stock)
      *wrote = true;
  }

  if (*wrote) {
    for (size_t i = 0; i < count; ++i)
      memcpy(view.data + patches[i].offset, patches[i].patched,
             patches[i].size);
  }

  return true;
}
}

#endif
