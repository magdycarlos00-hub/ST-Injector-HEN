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

#pragma once

#include <stddef.h>

#include "globals.h"
#include "xz.h"

#define STUB_TAG "[" NAME " stub] "

static int unpack(const unsigned char *in, size_t in_size, unsigned char *out,
                  size_t out_size) {
  struct xz_buf buf;
  struct xz_dec *dec;
  enum xz_ret ret;

  xz_crc32_init();

  dec = xz_dec_init(XZ_SINGLE, 0);

  if (!dec)
    return -1;

  buf.in = in;
  buf.in_pos = 0;
  buf.in_size = in_size;
  buf.out = out;
  buf.out_pos = 0;
  buf.out_size = out_size;

  ret = xz_dec_run(dec, &buf);

  xz_dec_end(dec);

  if (ret != XZ_STREAM_END)
    return (int)ret;

  return buf.out_pos == out_size ? 0 : -2;
}
