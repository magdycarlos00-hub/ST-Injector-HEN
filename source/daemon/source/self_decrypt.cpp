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

// Ported from etaHEN's libSelfDecryptor (selfpager.c).

#ifdef __PROSPERO__

#include "daemon.h"
#include "self.h"

#include "log.h"
#include "system.h"
#include "system_includes.h"

#include <dirent.h>
#include <sys/elf64.h>
#include <sys/mman.h>
#include <sys/stat.h>

namespace {

constexpr uint64_t kSuperpage = 0x200000;

constexpr size_t kVnodePager = 2;
constexpr size_t kSelfPager = 7;
constexpr size_t kPagers = 8;
constexpr size_t kPagerOps = 6;
constexpr size_t kScanChunk = 0x100000;

std::mutex pager_lock;
uintptr_t pager_table = 0;
uintptr_t vnode_ops = 0;
uintptr_t self_ops = 0;
bool pager_searched = false;

bool in_data(uint64_t value) {
  return value >= KERNEL_ADDRESS_DATA_BASE && value < KERNEL_ADDRESS_ALLPROC &&
         !(value & 7);
}

bool in_text(uint64_t value) {
  return value >= KERNEL_ADDRESS_TEXT_BASE && value < KERNEL_ADDRESS_DATA_BASE;
}

bool looks_like_ops(uint64_t address) {
  uint64_t ops[kPagerOps];
  size_t functions = 0;

  if (kernel_copyout(address, ops, sizeof(ops)))
    return false;

  for (uint64_t op : ops) {
    if (op && !in_text(op))
      return false;

    functions += op != 0;
  }

  return functions >= 3;
}

bool looks_like_table(const uint64_t *slots) {
  for (size_t i = 0; i < kPagers; i++) {
    if (!in_data(slots[i]))
      return false;

    for (size_t j = 0; j < i; j++)
      if (slots[i] == slots[j])
        return false;
  }

  for (size_t i = 0; i < kPagers; i++)
    if (!looks_like_ops(slots[i]))
      return false;

  return true;
}

bool find_pager_table() {
  std::vector<uint64_t> chunk(kScanChunk / sizeof(uint64_t) + kPagers);
  uintptr_t found = 0;
  size_t matches = 0;

  for (uintptr_t base = KERNEL_ADDRESS_DATA_BASE; base < KERNEL_ADDRESS_ALLPROC;
       base += kScanChunk) {
    size_t size = std::min<uintptr_t>(kScanChunk + kPagers * sizeof(uint64_t),
                                      KERNEL_ADDRESS_ALLPROC - base);

    if (kernel_copyout(base, chunk.data(), size)) {
      hen_log(WARN, "[Decrypt] Kernel read at data+0x%lx failed",
              (unsigned long)(base - KERNEL_ADDRESS_DATA_BASE));
      return false;
    }

    size_t slots = size / sizeof(uint64_t);

    for (size_t i = 0; i + kPagers <= slots && i * 8 < kScanChunk; i++) {
      if (!in_data(chunk[i]) || !looks_like_table(&chunk[i]))
        continue;

      matches++;
      found = base + i * sizeof(uint64_t);
      hen_log(INFO, "[Decrypt] Pager table candidate at data+0x%lx",
              (unsigned long)(found - KERNEL_ADDRESS_DATA_BASE));
    }
  }

  if (matches != 1) {
    hen_log(WARN, "[Decrypt] Found %zu pager table candidates, need exactly 1",
            matches);
    return false;
  }

  pager_table = found;
  vnode_ops = kernel_getlong(found + kVnodePager * sizeof(uint64_t));
  self_ops = kernel_getlong(found + kSelfPager * sizeof(uint64_t));

  return vnode_ops && self_ops && vnode_ops != self_ops;
}

bool pager_ready() {
  if (!pager_searched) {
    pager_searched = true;

    if (!find_pager_table())
      pager_table = 0;
  }

  return pager_table;
}

void *map_segment(int fd, const Elf64_Phdr &phdr, int index) {
  uint64_t offset = (uint64_t)index << 32;

  if ((kernel_get_fw_version() >> 16) >= 0x900)
    offset |= (phdr.p_vaddr & ~(phdr.p_align - 1)) & (kSuperpage - 1);

  uintptr_t slot = pager_table + kVnodePager * sizeof(uint64_t);

  kernel_setlong(slot, self_ops);
  void *mapped =
      mmap(nullptr, phdr.p_filesz, PROT_READ, MAP_PRIVATE, fd, (off_t)offset);
  kernel_setlong(slot, vnode_ops);

  return mapped;
}

enum class Result { Done, NotSelf, Failed };

Result decrypt_file(const std::string &source, const std::string &target) {
  int fd = open(source.c_str(), O_RDONLY);

  if (fd < 0)
    return Result::Failed;

  SelfHeader self{};
  Elf64_Ehdr elf{};

  if (pread(fd, &self, sizeof(self), 0) != sizeof(self) ||
      (self.magic != kOrbisMagic && self.magic != kProsperoMagic)) {
    close(fd);
    return Result::NotSelf;
  }

  off_t elf_offset = sizeof(self) + sizeof(SelfSegment) * self.segment_count;

  if (pread(fd, &elf, sizeof(elf), elf_offset) != sizeof(elf) ||
      memcmp(elf.e_ident, ELFMAG, SELFMAG)) {
    close(fd);
    return Result::Failed;
  }

  std::vector<Elf64_Phdr> phdrs(elf.e_phnum);
  ssize_t phdr_size = elf.e_phnum * sizeof(Elf64_Phdr);
  uint64_t out_size = 0;
  int version = -1;

  if (pread(fd, phdrs.data(), phdr_size, elf_offset + sizeof(elf)) !=
      phdr_size) {
    close(fd);
    return Result::Failed;
  }

  for (int i = 0; i < elf.e_phnum; i++) {
    out_size = std::max(out_size, phdrs[i].p_offset + phdrs[i].p_filesz);

    if (phdrs[i].p_type == kSceVersion)
      version = i;
  }

  std::vector<uint8_t> out(out_size);
  bool ok = out_size != 0;

  for (int i = 0; ok && i < elf.e_phnum; i++) {
    const Elf64_Phdr &phdr = phdrs[i];
    uint32_t type = phdr.p_type;

    if ((type != PT_LOAD && type != kSceDynlibData && type != kSceRelro &&
         type != kSceComment) ||
        !phdr.p_filesz)
      continue;

    void *mapped = map_segment(fd, phdr, i);

    if (mapped == MAP_FAILED) {
      hen_log(WARN, "[Decrypt] Segment %d of %s did not map: %s", i,
              source.c_str(), strerror(errno));
      ok = false;
      break;
    }

    if (mlock(mapped, phdr.p_filesz)) {
      hen_log(WARN, "[Decrypt] Segment %d of %s did not decrypt", i,
              source.c_str());
      ok = false;
    } else {
      memcpy(out.data() + phdr.p_offset, mapped, phdr.p_filesz);
    }

    munmap(mapped, phdr.p_filesz);
  }

  struct stat st;

  if (ok && version >= 0) {
    const Elf64_Phdr &phdr = phdrs[version];

    ok = !fstat(fd, &st) &&
         pread(fd, out.data() + phdr.p_offset, phdr.p_filesz,
               st.st_size - phdr.p_filesz) == (ssize_t)phdr.p_filesz;
  }

  close(fd);

  if (!ok)
    return Result::Failed;

  memcpy(out.data(), &elf, sizeof(elf));
  memcpy(out.data() + sizeof(elf), phdrs.data(), phdr_size);

  int out_fd = open(target.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);

  if (out_fd < 0)
    return Result::Failed;

  ok = write_all(out_fd, out.data(), out.size());
  close(out_fd);

  if (!ok) {
    unlink(target.c_str());
    return Result::Failed;
  }

  hen_log(INFO, "[Decrypt] %s -> %s", source.c_str(), target.c_str());

  return Result::Done;
}

bool wanted_file(const char *name) {
  const char *extension = strrchr(name, '.');

  if (!extension)
    return false;

  for (const char *wanted : {".elf", ".self", ".prx", ".sprx", ".bin"})
    if (!strcasecmp(extension, wanted))
      return true;

  return false;
}

bool skipped_mount(const std::string &source, const char *name) {
  return source == "/mnt/sandbox/pfsmnt" &&
         strlen(name) == strlen("PPSA00000-app0-patch0-union") &&
         !strcmp(name + 9, "-app0-patch0-union");
}

void decrypt_tree(const std::string &source, const std::string &target,
                  int &decrypted, int &failed) {
  DIR *dir = opendir(source.c_str());

  if (!dir)
    return;

  mkdir(target.c_str(), 0777);

  while (dirent *entry = readdir(dir)) {
    const char *name = entry->d_name;

    if (!strcmp(name, ".") || !strcmp(name, ".."))
      continue;

    std::string in = source + "/" + name;
    std::string out = target + "/" + name;

    if (entry->d_type == DT_DIR) {
      if (!skipped_mount(source, name))
        decrypt_tree(in, out, decrypted, failed);

      continue;
    }

    if (entry->d_type != DT_REG || !wanted_file(name))
      continue;

    Result result = decrypt_file(in, out);

    if (result == Result::Done)
      decrypted++;
    else if (result == Result::Failed)
      failed++;
  }

  closedir(dir);
}

}

bool decrypt_game_selfs(const std::string &target, int &decrypted,
                        int &failed) {
  std::lock_guard<std::mutex> guard(pager_lock);

  decrypted = 0;
  failed = 0;

  if (!pager_ready()) {
    hen_log(ERROR, "[Decrypt] No pager table on this firmware, nothing done");
    return false;
  }

  hen_log(INFO, "[Decrypt] Pager table at data+0x%lx, firmware %x",
          (unsigned long)(pager_table - KERNEL_ADDRESS_DATA_BASE),
          kernel_get_fw_version() >> 16);
  decrypt_tree("/mnt/sandbox/pfsmnt", target, decrypted, failed);
  hen_log(INFO, "[Decrypt] Done: %d decrypted, %d failed", decrypted, failed);

  return !failed;
}

#endif
