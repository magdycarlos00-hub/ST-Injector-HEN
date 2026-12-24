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

#include <stddef.h>
#include <stdint.h>

#include "xz_unpack.h"

#include "packed_elf.c"
#include "packed_loader.c"

#define SCRATCH_SIZE 0x80000
#define LOADER_ATTEMPTS 100

#define ELFX_SYS_write 4
#define ELFX_SYS_open 5
#define ELFX_SYS_close 6
#define ELFX_SYS_unlink 10
#define ELFX_SYS_rename 128
#define ELFX_SYS_socket 97
#define ELFX_SYS_connect 98
#define ELFX_SYS_sendto 133
#define ELFX_SYS_shutdown 134
#define ELFX_SYS_nanosleep 240
#define ELFX_ELFLDR_PORT 9021
#define ELFX_O_WRONLY 0x0001
#define ELFX_O_CREAT 0x0200
#define ELFX_O_TRUNC 0x0400
#define ELFX_SAVE_PATH "/data/payload.bin"
#define ELFX_SAVE_TEMP "/data/payload.bin.tmp"

__attribute__((used, retain)) static const char platform_marker[] =
    "\"platform\":\"" PLATFORM_NAME "\",\"version\":\"" HEN_VERSION
    "\",\"build\":\"" HEN_BUILD "\"";

static unsigned char *arena;
static unsigned long arena_size;
static unsigned long arena_used;

void *memcpy(void *dest, const void *src, size_t size) {
  void *result = dest;

  __asm__ __volatile__("rep movsb"
                       : "+D"(dest), "+S"(src), "+c"(size)
                       :
                       : "memory");

  return result;
}

void *memmove(void *dest, const void *src, size_t size) {
  unsigned char *to = dest;
  const unsigned char *from = src;

  if (!size || to == from)
    return dest;

  if (to < from || to >= from + size)
    return memcpy(dest, src, size);

  to += size - 1;
  from += size - 1;

  __asm__ __volatile__("std\n\trep movsb\n\tcld"
                       : "+D"(to), "+S"(from), "+c"(size)
                       :
                       : "memory", "cc");

  return dest;
}

void *memset(void *dest, int value, size_t size) {
  void *result = dest;

  __asm__ __volatile__("rep stosb"
                       : "+D"(dest), "+c"(size)
                       : "a"(value)
                       : "memory");

  return result;
}

int memcmp(const void *a, const void *b, size_t size) {
  const unsigned char *left = a;
  const unsigned char *right = b;

  for (size_t i = 0; i < size; i++)
    if (left[i] != right[i])
      return left[i] - right[i];

  return 0;
}

void *malloc(size_t size) {
  size = (size + 15) & ~(size_t)15;

  if (!arena || arena_used + size > arena_size)
    return NULL;

  void *result = arena + arena_used;

  arena_used += size;

  return result;
}

void free(void *ptr) { (void)ptr; }

#include "elf_exec.h"

static void klog_value(const char *label, unsigned long value) {
  static const char digits[] = "0123456789abcdef";
  char line[96];
  unsigned long length = 0;
  int shift = 60;

  while (label[length] && length < 64) {
    line[length] = label[length];
    length++;
  }

  line[length++] = '0';
  line[length++] = 'x';

  while (shift > 0 && !((value >> shift) & 15))
    shift -= 4;

  for (; shift >= 0; shift -= 4)
    line[length++] = digits[(value >> shift) & 15];

  line[length++] = '\n';
  line[length] = 0;

  elfx_klog(line);
}

struct elfx_sockaddr_in {
  unsigned char length;
  unsigned char family;
  unsigned short port;
  unsigned int address;
  unsigned char zero[8];
};

static void elfx_sleep_ms(long ms) {
  long timespec[2] = {ms / 1000, (ms % 1000) * 1000000};

  elfx_sys(ELFX_SYS_nanosleep, (long)timespec, 0, 0, 0, 0, 0);
}

static long elfx_connect_loader(void) {
  struct elfx_sockaddr_in address = {0};
  long fd = elfx_sys(ELFX_SYS_socket, 2, 1, 0, 0, 0, 0);

  if (fd < 0)
    return fd;

  address.length = sizeof(address);
  address.family = 2;
  address.port =
      (unsigned short)((ELFX_ELFLDR_PORT << 8) | (ELFX_ELFLDR_PORT >> 8));
  address.address = 0x0100007f;

  if (elfx_sys(ELFX_SYS_connect, fd, (long)&address, sizeof(address), 0, 0, 0) <
      0) {
    elfx_sys(ELFX_SYS_close, fd, 0, 0, 0, 0, 0);
    return -1;
  }

  return fd;
}

static int elfx_send_elf(long fd, const unsigned char *elf,
                         unsigned long size) {
  unsigned long sent = 0;

  while (sent < size) {
    long count =
        elfx_sys(ELFX_SYS_sendto, fd, (long)(elf + sent), size - sent, 0, 0, 0);

    if (count <= 0) {
      elfx_sys(ELFX_SYS_close, fd, 0, 0, 0, 0, 0);
      klog_value(STUB_TAG "elfldr send failed, bytes sent ", sent);
      return -1;
    }

    sent += (unsigned long)count;
  }

  elfx_sys(ELFX_SYS_shutdown, fd, 1, 0, 0, 0, 0);
  elfx_sys(ELFX_SYS_close, fd, 0, 0, 0, 0, 0);

  return 0;
}

static void mark_stub_loader(unsigned char *elf, unsigned long size) {
  static const char flag[] = "NEXHEN_STUB_LOADER=0";
  const unsigned long length = sizeof(flag) - 1;

  for (unsigned long i = 0; i + length <= size; i++) {
    if (elf[i] == 'N' && !memcmp(elf + i, flag, length)) {
      elf[i + length - 1] = '1';
      return;
    }
  }

  elfx_klog(STUB_TAG "loader flag not found in the image\n");
}

static long start_loader(void) {
  unsigned long size = ELFX_ROUND_PG(unpacked_loader_size);
  unsigned char *loader = elfx_map(size, ELFX_PROT_READ | ELFX_PROT_WRITE);
  int result;
  long fd = -1;

  elfx_klog(STUB_TAG "no loader on port 9021, starting one\n");

  if (!loader) {
    elfx_klog(STUB_TAG "cannot map the loader buffer\n");
    return -1;
  }

  arena_used = 0;
  result =
      unpack(packed_loader, packed_loader_size, loader, unpacked_loader_size);

  if (result) {
    klog_value(STUB_TAG "loader unpack failed, code ", (unsigned int)result);
  } else {
    result = elfx_exec(loader);

    if (result)
      klog_value(STUB_TAG "loader returned ", (unsigned int)result);
  }

  elfx_sys(ELFX_SYS_munmap, (long)loader, (long)size, 0, 0, 0, 0);

  if (result)
    return -1;

  for (int attempt = 0; attempt < LOADER_ATTEMPTS && fd < 0; attempt++) {
    fd = elfx_connect_loader();

    if (fd < 0)
      elfx_sleep_ms(100);
  }

  return fd;
}

extern const unsigned char __bin_end[];

int _start(void);

static long elfx_write_file(const char *path, const unsigned char *data,
                            unsigned long size) {
  unsigned long written = 0;
  long fd =
      elfx_sys(ELFX_SYS_open, (long)path,
               ELFX_O_WRONLY | ELFX_O_CREAT | ELFX_O_TRUNC, 0777, 0, 0, 0);

  if (fd < 0)
    return fd;

  while (written < size) {
    long count = elfx_sys(ELFX_SYS_write, fd, (long)(data + written),
                          size - written, 0, 0, 0);

    if (count <= 0) {
      elfx_sys(ELFX_SYS_close, fd, 0, 0, 0, 0, 0);

      return count ? count : -5;
    }

    written += (unsigned long)count;
  }

  elfx_sys(ELFX_SYS_close, fd, 0, 0, 0, 0, 0);

  return 0;
}

static void elfx_save_image(void) {
  const unsigned char *image = (const unsigned char *)_start;
  unsigned long size = (unsigned long)(__bin_end - image);
  unsigned long mapped = ELFX_ROUND_PG(size);
  unsigned char *copy = elfx_map(mapped, ELFX_PROT_READ | ELFX_PROT_WRITE);
  long result;

  if (!copy) {
    elfx_klog(STUB_TAG "cannot map a copy of the image\n");

    return;
  }

  memcpy(copy, image, size);
  result = elfx_write_file(ELFX_SAVE_TEMP, copy, size);

  if (!result)
    result = elfx_sys(ELFX_SYS_rename, (long)ELFX_SAVE_TEMP,
                      (long)ELFX_SAVE_PATH, 0, 0, 0, 0);

  elfx_sys(ELFX_SYS_munmap, (long)copy, (long)mapped, 0, 0, 0, 0);

  if (result < 0) {
    elfx_sys(ELFX_SYS_unlink, (long)ELFX_SAVE_TEMP, 0, 0, 0, 0, 0);
    klog_value(STUB_TAG "the image was not saved, errno ",
               (unsigned long)-result);
  }
}

__attribute__((section(".text._start"))) int _start(void) {
  elfx_save_image();

  unsigned long out_size = ELFX_ROUND_PG(unpacked_elf_size);
  unsigned char *scratch =
      elfx_map(SCRATCH_SIZE, ELFX_PROT_READ | ELFX_PROT_WRITE);
  unsigned char *elf = elfx_map(out_size, ELFX_PROT_READ | ELFX_PROT_WRITE);
  int result = -3;

  long fd = -1;

  if (scratch && elf) {
    arena = scratch;
    arena_size = SCRATCH_SIZE;
    arena_used = 0;

    result = unpack(packed_elf, packed_elf_size, elf, unpacked_elf_size);

    if (result) {
      klog_value(STUB_TAG "unpack failed, code ", (unsigned int)result);
    } else {
      fd = elfx_connect_loader();

      if (fd < 0) {
        fd = start_loader();

        if (fd >= 0)
          mark_stub_loader(elf, unpacked_elf_size);
      }

      if (fd < 0) {
        elfx_klog(STUB_TAG "cannot reach the ELF loader on port 9021\n");
        result = -1;
      } else {
        result = elfx_send_elf(fd, elf, unpacked_elf_size);

        if (!result)
          elfx_klog(STUB_TAG "handed to the loader\n");
      }
    }
  } else {
    elfx_klog(STUB_TAG "cannot map the unpack buffers\n");
  }

  if (elf)
    elfx_sys(ELFX_SYS_munmap, (long)elf, (long)out_size, 0, 0, 0, 0);

  if (scratch)
    elfx_sys(ELFX_SYS_munmap, (long)scratch, SCRATCH_SIZE, 0, 0, 0, 0);

  return result;
}
