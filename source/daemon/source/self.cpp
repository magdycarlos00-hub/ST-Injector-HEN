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

#include "self.h"

#include "daemon.h"

#include "system_includes.h"

static constexpr uint16_t kSceDynamic = 0xFE18;

static constexpr uint64_t kPropSigned = 1ull << 2;
static constexpr uint64_t kPropBlocks = 1ull << 11;
static constexpr unsigned kPropBlockShift = 12;
static constexpr uint64_t kPropDigests = 1ull << 16;
static constexpr unsigned kPropIndexShift = 20;

static constexpr uint64_t kBlockBits = 2;
static constexpr size_t kBlockSize = 0x4000;
static constexpr size_t kDigestSize = 0x20;
static constexpr size_t kMetaBlockSize = 80;
static constexpr size_t kMetaFooterFlag = 48;
static constexpr size_t kSignatureSize = 0x100;
static constexpr size_t kMaxImage = 0x10000000;

static constexpr uint64_t kFakeAuthId = 0x3100000000000002;
static constexpr uint64_t kFakeType = 1;
static constexpr uint64_t kFakeVersion = 0x03500000;
static constexpr uint16_t kNpdrmBlock = 3;

struct SelfExInfo {
  uint64_t authid;
  uint64_t type;
  uint64_t app_version;
  uint64_t fw_version;
  uint8_t digest[kDigestSize];
};

struct SelfNpdrmBlock {
  uint16_t type;
  uint8_t pad[14];
  uint8_t content_id[19];
  uint8_t random_pad[13];
};

static_assert(sizeof(SelfHeader) == 0x20 && sizeof(SelfSegment) == 0x20 &&
              sizeof(SelfExInfo) == 0x40 && sizeof(SelfNpdrmBlock) == 0x30);

static size_t align16(size_t value) {
  return (value + 15) & ~static_cast<size_t>(15);
}

static bool in_range(uint64_t offset, uint64_t length, size_t size) {
  return offset <= size && length <= size - offset;
}

static bool read_elf(const uint8_t *data, size_t size, Elf64_Ehdr &ehdr,
                     std::vector<Elf64_Phdr> &phdrs) {
  if (!data || !in_range(0, sizeof(ehdr), size))
    return false;

  memcpy(&ehdr, data, sizeof(ehdr));

  if (memcmp(ehdr.e_ident, ELFMAG, SELFMAG) ||
      ehdr.e_ident[EI_CLASS] != ELFCLASS64 ||
      ehdr.e_phentsize != sizeof(Elf64_Phdr) ||
      ehdr.e_phoff < sizeof(Elf64_Ehdr) ||
      !in_range(ehdr.e_phoff, ehdr.e_phnum * sizeof(Elf64_Phdr), size))
    return false;

  phdrs.resize(ehdr.e_phnum);

  if (ehdr.e_phnum)
    memcpy(phdrs.data(), data + ehdr.e_phoff,
           phdrs.size() * sizeof(Elf64_Phdr));

  return true;
}

bool elf_is_module(const uint8_t *data, size_t size) {
  Elf64_Ehdr ehdr;
  std::vector<Elf64_Phdr> phdrs;

  if (!read_elf(data, size, ehdr, phdrs))
    return false;

  if (ehdr.e_type == kSceDynamic)
    return true;

  for (const Elf64_Phdr &phdr : phdrs)
    if (phdr.p_type == kSceDynlibData)
      return true;

  return false;
}

bool elf_to_fself(const uint8_t *data, size_t size,
                  std::vector<uint8_t> &self) {
  Elf64_Ehdr ehdr;
  std::vector<Elf64_Phdr> phdrs;

  self.clear();

  if (size > kMaxImage || !read_elf(data, size, ehdr, phdrs))
    return false;

  std::vector<size_t> signed_segments;
  const Elf64_Phdr *version = nullptr;

  for (size_t i = 0; i < phdrs.size(); ++i) {
    const Elf64_Phdr &phdr = phdrs[i];

    if (!in_range(phdr.p_offset, phdr.p_filesz, size))
      return false;

    if (phdr.p_type == kSceVersion && phdr.p_filesz)
      version = &phdr;

    if (phdr.p_type == PT_LOAD || phdr.p_type == kSceRelro ||
        phdr.p_type == kSceDynlibData || phdr.p_type == kSceComment)
      signed_segments.push_back(i);
  }

  const size_t count = signed_segments.size() * 2;
  const size_t elf_header = align16(std::max<size_t>(
      ehdr.e_ehsize, ehdr.e_phoff + phdrs.size() * sizeof(Elf64_Phdr)));
  const size_t elf_at = sizeof(SelfHeader) + count * sizeof(SelfSegment);
  const size_t header_size =
      elf_at + elf_header + sizeof(SelfExInfo) + sizeof(SelfNpdrmBlock);
  const size_t meta_size =
      count * kMetaBlockSize + kMetaBlockSize + kSignatureSize;

  if (header_size > UINT16_MAX || meta_size > UINT16_MAX)
    return false;

  std::vector<SelfSegment> entries(count);
  size_t offset = header_size + meta_size;

  for (size_t k = 0; k < signed_segments.size(); ++k) {
    const Elf64_Phdr &phdr = phdrs[signed_segments[k]];
    SelfSegment &meta = entries[k * 2];
    SelfSegment &body = entries[k * 2 + 1];
    const size_t digests =
        (phdr.p_filesz + kBlockSize - 1) / kBlockSize * kDigestSize;

    meta.flags = kPropSigned | kPropDigests |
                 static_cast<uint64_t>(k * 2 + 1) << kPropIndexShift;
    meta.offset = offset;
    meta.compressed_size = meta.uncompressed_size = digests;
    offset = align16(offset + digests);

    body.flags = kPropSigned | kPropBlocks | kBlockBits << kPropBlockShift |
                 static_cast<uint64_t>(signed_segments[k]) << kPropIndexShift;
    body.offset = offset;
    body.compressed_size = body.uncompressed_size = phdr.p_filesz;
    offset = align16(offset + phdr.p_filesz);
  }

  const size_t file_size = offset;

  self.assign(file_size + (version ? version->p_filesz : 0), 0);

  SelfHeader head{};

  head.magic = kOrbisMagic;
  head.mode = 1;
  head.endian = 1;
  head.attributes = 0x12;
  head.key_type = 0x101;
  head.header_size = static_cast<uint16_t>(header_size);
  head.metadata_size = static_cast<uint16_t>(meta_size);
  head.file_size = file_size;
  head.segment_count = static_cast<uint16_t>(count);
  head.flags = 0x22;

  uint8_t *out = self.data();

  memcpy(out, &head, sizeof(head));

  if (count)
    memcpy(out + sizeof(head), entries.data(), count * sizeof(SelfSegment));

  Elf64_Ehdr stripped = ehdr;

  stripped.e_shnum = 0;
  memcpy(out + elf_at, &stripped, sizeof(stripped));

  if (!phdrs.empty())
    memcpy(out + elf_at + ehdr.e_phoff, phdrs.data(),
           phdrs.size() * sizeof(Elf64_Phdr));

  SelfExInfo info{};

  info.authid = kFakeAuthId;
  info.type = kFakeType;
  info.app_version = kFakeVersion;
  info.fw_version = kFakeVersion;
  sha256_digest(data, size, info.digest);
  memcpy(out + elf_at + elf_header, &info, sizeof(info));

  SelfNpdrmBlock npdrm{};

  npdrm.type = kNpdrmBlock;
  memcpy(out + elf_at + elf_header + sizeof(info), &npdrm, sizeof(npdrm));

  const uint32_t footer_flag = 0x10000;

  memcpy(out + header_size + count * kMetaBlockSize + kMetaFooterFlag,
         &footer_flag, sizeof(footer_flag));

  for (size_t k = 0; k < signed_segments.size(); ++k) {
    const Elf64_Phdr &phdr = phdrs[signed_segments[k]];

    if (phdr.p_filesz)
      memcpy(out + entries[k * 2 + 1].offset, data + phdr.p_offset,
             phdr.p_filesz);
  }

  if (version)
    memcpy(out + file_size, data + version->p_offset, version->p_filesz);

  return true;
}
