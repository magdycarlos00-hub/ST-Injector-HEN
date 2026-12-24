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

#include "daemon.h"
#include "log.h"

#include <stdlib.h>
#include <string.h>

#include <cstdio>

extern "C" {
#include "aes.h"
}

static_assert(AES_KEYLEN == 32 && AES_BLOCKLEN == 16,
              "mc4 needs AES-256, build it with AES_FLAGS");

static const unsigned char MC4_KEY[] = "304c6528f659c766110239a51cl5dd9c";
static const unsigned char MC4_IV[] = "u@}kzW2u[u(8DWar";

static int base64_value(unsigned char c) {
  if (c >= 'A' && c <= 'Z')
    return c - 'A';

  if (c >= 'a' && c <= 'z')
    return c - 'a' + 26;

  if (c >= '0' && c <= '9')
    return c - '0' + 52;

  if (c == '+')
    return 62;

  if (c == '/')
    return 63;

  return c == '=' ? 0 : -1;
}

static uint8_t *base64_decode(const uint8_t *src, size_t len, size_t *out_len) {
  size_t count = 0;

  for (size_t i = 0; i < len; i++)
    if (base64_value(src[i]) >= 0)
      count++;

  if (!count || count % 4)
    return nullptr;

  uint8_t *out = (uint8_t *)malloc(count / 4 * 3);

  if (!out)
    return nullptr;

  uint8_t *pos = out;
  int block[4];
  size_t filled = 0;
  int pad = 0;

  for (size_t i = 0; i < len; i++) {
    int value = base64_value(src[i]);

    if (value < 0)
      continue;

    if (src[i] == '=')
      pad++;

    block[filled++] = value;

    if (filled < 4)
      continue;

    *pos++ = (uint8_t)((block[0] << 2) | (block[1] >> 4));
    *pos++ = (uint8_t)((block[1] << 4) | (block[2] >> 2));
    *pos++ = (uint8_t)((block[2] << 6) | block[3]);
    filled = 0;

    if (pad) {
      if (pad > 2) {
        free(out);
        return nullptr;
      }

      pos -= pad;
      break;
    }
  }

  *out_len = (size_t)(pos - out);

  return out;
}

uint8_t *mc4_decrypt(const uint8_t *data, size_t size, size_t *out_size) {
  size_t raw_size = 0;
  uint8_t *raw = base64_decode(data, size, &raw_size);

  if (!raw) {
    hen_log(ERROR, "[Cheats] MC4 text of %zu bytes is not valid base64", size);
    return nullptr;
  }

  if (raw_size < AES_BLOCKLEN || (raw_size % AES_BLOCKLEN) != 0) {
    hen_log(ERROR, "[Cheats] MC4 data of %zu bytes is not whole AES blocks",
            raw_size);
    free(raw);
    return nullptr;
  }

  uint8_t *plain = (uint8_t *)calloc(raw_size + 1, sizeof(uint8_t));

  if (!plain) {
    free(raw);
    return nullptr;
  }

  memcpy(plain, raw, raw_size);
  free(raw);

  struct AES_ctx ctx;

  AES_init_ctx_iv(&ctx, MC4_KEY, MC4_IV);
  AES_CBC_decrypt_buffer(&ctx, plain, raw_size);

  size_t pad = plain[raw_size - 1];

  if (pad && pad <= AES_BLOCKLEN && pad <= raw_size)
    raw_size -= pad;

  plain[raw_size] = 0;
  *out_size = raw_size;

  return plain;
}

static constexpr uint32_t round_constants[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
    0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
    0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

static uint32_t rotate_right(uint32_t value, unsigned bits) {
  return (value >> bits) | (value << (32 - bits));
}

static void sha256_block(uint32_t state[8], const uint8_t *block) {
  uint32_t schedule[64];

  for (int i = 0; i < 16; i++)
    schedule[i] = (uint32_t)block[i * 4] << 24 |
                  (uint32_t)block[i * 4 + 1] << 16 |
                  (uint32_t)block[i * 4 + 2] << 8 | block[i * 4 + 3];

  for (int i = 16; i < 64; i++) {
    const uint32_t low = rotate_right(schedule[i - 15], 7) ^
                         rotate_right(schedule[i - 15], 18) ^
                         (schedule[i - 15] >> 3);
    const uint32_t high = rotate_right(schedule[i - 2], 17) ^
                          rotate_right(schedule[i - 2], 19) ^
                          (schedule[i - 2] >> 10);

    schedule[i] = schedule[i - 16] + low + schedule[i - 7] + high;
  }

  uint32_t v[8];

  memcpy(v, state, sizeof(v));

  for (int i = 0; i < 64; i++) {
    const uint32_t sum1 =
        rotate_right(v[4], 6) ^ rotate_right(v[4], 11) ^ rotate_right(v[4], 25);
    const uint32_t choose = (v[4] & v[5]) ^ (~v[4] & v[6]);
    const uint32_t first =
        v[7] + sum1 + choose + round_constants[i] + schedule[i];
    const uint32_t sum0 =
        rotate_right(v[0], 2) ^ rotate_right(v[0], 13) ^ rotate_right(v[0], 22);
    const uint32_t majority = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
    const uint32_t second = sum0 + majority;

    memmove(v + 1, v, 7 * sizeof(uint32_t));

    v[4] += first;
    v[0] = first + second;
  }

  for (int i = 0; i < 8; i++)
    state[i] += v[i];
}

void sha256_digest(const uint8_t *data, size_t size, uint8_t digest[32]) {
  uint32_t state[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                       0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  size_t done = 0;

  for (; size - done >= 64; done += 64)
    sha256_block(state, data + done);

  uint8_t tail[128]{};
  const size_t left = size - done;

  if (left)
    memcpy(tail, data + done, left);

  tail[left] = 0x80;

  const size_t tail_size = left < 56 ? 64 : 128;
  const uint64_t bits = (uint64_t)size * 8;

  for (int i = 0; i < 8; i++)
    tail[tail_size - 1 - i] = (uint8_t)(bits >> (8 * i));

  for (size_t at = 0; at < tail_size; at += 64)
    sha256_block(state, tail + at);

  for (int i = 0; i < 32; i++)
    digest[i] = (uint8_t)(state[i / 4] >> (24 - 8 * (i % 4)));
}

std::string sha256_hex(const uint8_t *data, size_t size) {
  uint8_t digest[32];
  char text[65];

  sha256_digest(data, size, digest);

  for (int i = 0; i < 32; i++)
    snprintf(text + i * 2, sizeof(text) - i * 2, "%02x", digest[i]);

  return text;
}
