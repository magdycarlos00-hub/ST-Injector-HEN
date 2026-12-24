/*
Copyright (C) 2025 John Törnblom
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

#include "xz_unpack.h"

#define ELFX_MAP_PRIVATE 0x0002
#define ELFX_MAP_ANONYMOUS 0x1000

#define ELFX_PROT_READ 1
#define ELFX_PROT_WRITE 2
#define ELFX_PROT_EXEC 4

#define ELFX_PAGE_SIZE 0x4000
#define ELFX_ROUND_PG(x) (((x) + (ELFX_PAGE_SIZE - 1)) & ~(ELFX_PAGE_SIZE - 1))
#define ELFX_TRUNC_PG(x) ((x) & ~(ELFX_PAGE_SIZE - 1))

#define ELFX_SYS_munmap 73
#define ELFX_SYS_mmap 477
#define ELFX_SYS_mdbg_service 601

#define ELFX_PT_LOAD 1
#define ELFX_R_X86_64_RELATIVE 8
#define ELFX_SHT_RELA 4

typedef struct {
  unsigned char e_ident[16];
  unsigned short e_type;
  unsigned short e_machine;
  unsigned int e_version;
  unsigned long e_entry;
  unsigned long e_phoff;
  unsigned long e_shoff;
  unsigned int e_flags;
  unsigned short e_ehsize;
  unsigned short e_phentsize;
  unsigned short e_phnum;
  unsigned short e_shentsize;
  unsigned short e_shnum;
  unsigned short e_shstrndx;
} elfx_ehdr;

typedef struct {
  unsigned int p_type;
  unsigned int p_flags;
  unsigned long p_offset;
  unsigned long p_vaddr;
  unsigned long p_paddr;
  unsigned long p_filesz;
  unsigned long p_memsz;
  unsigned long p_align;
} elfx_phdr;

typedef struct {
  unsigned int sh_name;
  unsigned int sh_type;
  unsigned long sh_flags;
  unsigned long sh_addr;
  unsigned long sh_offset;
  unsigned long sh_size;
  unsigned int sh_link;
  unsigned int sh_info;
  unsigned long sh_addralign;
  unsigned long sh_entsize;
} elfx_shdr;

typedef struct {
  unsigned long r_offset;
  unsigned long r_info;
  long r_addend;
} elfx_rela;

static inline long elfx_sys(long n, long a, long b, long c, long d, long e,
                            long f) {
  register long r10 __asm__("r10") = d;
  register long r8 __asm__("r8") = e;
  register long r9 __asm__("r9") = f;
  unsigned long ret;
  char failed;

  __asm__ __volatile__("syscall"
                       : "=a"(ret), "=@ccc"(failed), "+r"(r10), "+r"(r8),
                         "+r"(r9)
                       : "a"(n), "D"(a), "S"(b), "d"(c)
                       : "rcx", "r11", "memory");

  return failed ? -(long)ret : (long)ret;
}

static inline void elfx_klog(const char *text) {
  elfx_sys(ELFX_SYS_mdbg_service, 7, (long)text, 0, 0, 0, 0);
}

static inline void *elfx_map(unsigned long size, int prot) {
  long result = elfx_sys(ELFX_SYS_mmap, 0, (long)size, prot,
                         ELFX_MAP_PRIVATE | ELFX_MAP_ANONYMOUS, -1, 0);

  return result < 0 ? NULL : (void *)result;
}

static inline int elfx_exec(unsigned char *elf) {
  elfx_ehdr *ehdr = (elfx_ehdr *)elf;
  elfx_phdr *phdr = (elfx_phdr *)(elf + ehdr->e_phoff);
  elfx_shdr *shdr = (elfx_shdr *)(elf + ehdr->e_shoff);
  unsigned long min_vaddr = -1;
  unsigned long max_vaddr = 0;
  unsigned long img_size = 0;
  unsigned char *img = 0;
  void (*entry)(void);

  if (ehdr->e_ident[0] != 0x7f || ehdr->e_ident[1] != 'E' ||
      ehdr->e_ident[2] != 'L' || ehdr->e_ident[3] != 'F') {
    elfx_klog(STUB_TAG "unpacked data is not an ELF\n");

    return -1;
  }

  for (int i = 0; i < ehdr->e_phnum; i++) {
    if (phdr[i].p_vaddr < min_vaddr)
      min_vaddr = phdr[i].p_vaddr;

    if (max_vaddr < phdr[i].p_vaddr + phdr[i].p_memsz)
      max_vaddr = phdr[i].p_vaddr + phdr[i].p_memsz;
  }

  min_vaddr = ELFX_TRUNC_PG(min_vaddr);
  max_vaddr = ELFX_ROUND_PG(max_vaddr);
  img_size = max_vaddr - min_vaddr;

  if (!(img = elfx_map(img_size,
                       ELFX_PROT_READ | ELFX_PROT_WRITE | ELFX_PROT_EXEC))) {
    elfx_klog(STUB_TAG "cannot map the image\n");

    return -2;
  }

  for (int i = 0; i < ehdr->e_phnum; i++) {
    switch (phdr[i].p_type) {
    case ELFX_PT_LOAD:
      if (phdr[i].p_memsz && phdr[i].p_filesz)
        memcpy(img + phdr[i].p_vaddr, elf + phdr[i].p_offset, phdr[i].p_filesz);

      break;
    }
  }

  for (int i = 0; i < ehdr->e_shnum; i++) {
    if (shdr[i].sh_type != ELFX_SHT_RELA)
      continue;

    elfx_rela *rela = (elfx_rela *)(elf + shdr[i].sh_offset);

    for (unsigned long j = 0; j < shdr[i].sh_size / sizeof(elfx_rela); j++) {
      if ((rela[j].r_info & 0xffffffffl) == ELFX_R_X86_64_RELATIVE) {
        void *loc = (img + rela[j].r_offset);
        void *val = (img + rela[j].r_addend);

        memcpy(loc, &val, sizeof(val));
      }
    }
  }

  elfx_klog(STUB_TAG "entering the unpacked image\n");

  entry = (void *)(img + ehdr->e_entry);
  entry();

  elfx_sys(ELFX_SYS_munmap, (long)img, (long)img_size, 0, 0, 0, 0);

  return 0;
}
