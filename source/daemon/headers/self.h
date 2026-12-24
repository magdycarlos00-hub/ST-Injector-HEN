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

#include <cstddef>
#include <cstdint>
#include <vector>

constexpr uint32_t kOrbisMagic = 0x1D3D154F;
constexpr uint32_t kProsperoMagic = 0xEEF51454;
constexpr uint32_t kSceDynlibData = 0x61000000;
constexpr uint32_t kSceRelro = 0x61000010;
constexpr uint32_t kSceComment = 0x6FFFFF00;
constexpr uint32_t kSceVersion = 0x6FFFFF01;

struct SelfHeader {
  uint32_t magic;
  uint8_t version;
  uint8_t mode;
  uint8_t endian;
  uint8_t attributes;
  uint32_t key_type;
  uint16_t header_size;
  uint16_t metadata_size;
  uint64_t file_size;
  uint16_t segment_count;
  uint16_t flags;
  uint8_t pad[4];
};

struct SelfSegment {
  uint64_t flags;
  uint64_t offset;
  uint64_t compressed_size;
  uint64_t uncompressed_size;
};

bool elf_is_module(const uint8_t *data, size_t size);

bool elf_to_fself(const uint8_t *data, size_t size, std::vector<uint8_t> &self);
