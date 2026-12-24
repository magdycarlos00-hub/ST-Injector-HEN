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

#include <errno.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

#include "payload.h"
#include "unpacked_size.h"
#include "xz_unpack.h"

#ifdef __ORBIS__
#include "elf_exec.h"
#include "loader_size.h"

#define CONNECT_ATTEMPTS 3
#define LOADER_ATTEMPTS 100

extern const uint8_t _binary_elfldr_elf_xz_start[];
extern const uint8_t _binary_elfldr_elf_xz_end[];
#else
#define CONNECT_ATTEMPTS 50
#endif

extern const uint8_t _binary_nexHEN_elf_xz_start[];
extern const uint8_t _binary_nexHEN_elf_xz_end[];

__attribute__((used, retain)) static const char platform_marker[] =
    "\"platform\":\"" PLATFORM_NAME "\",\"version\":\"" HEN_VERSION
    "\",\"build\":\"" HEN_BUILD "\"";

static void say(const char *format, ...) {
  char line[240];
  va_list args;

  va_start(args, format);
  vsnprintf(line, sizeof(line), format, args);
  va_end(args);

#ifdef __ORBIS__
  char message[240];

  snprintf(message, sizeof(message), "<118>%s", line);
  elfx_klog(message);
#else
  printf("<118>%s", line);
#endif
}

static int connect_loader(int attempts) {
  struct sockaddr_in address;

  memset(&address, 0, sizeof(address));

  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = htons(ELFLDR_PORT);

  for (int attempt = 0; attempt < attempts; attempt++) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd < 0)
      return -1;

    if (!connect(fd, (struct sockaddr *)&address, sizeof(address)))
      return fd;

    close(fd);
    usleep(100000);
  }

  return -1;
}

#ifdef __ORBIS__
static void mark_stub_loader(uint8_t *elf, size_t size) {
  static const char flag[] = "NEXHEN_STUB_LOADER=0";
  const size_t length = sizeof(flag) - 1;

  for (size_t i = 0; i + length <= size; i++) {
    if (elf[i] == 'N' && !memcmp(elf + i, flag, length)) {
      elf[i + length - 1] = '1';
      say(STUB_TAG "marked the loader as started by the stub\n");
      return;
    }
  }

  say(STUB_TAG "loader flag not found in the image\n");
}

static int start_loader(void) {
  size_t in_size =
      (size_t)(_binary_elfldr_elf_xz_end - _binary_elfldr_elf_xz_start);
  size_t out_size = UNPACKED_LOADER_SIZE;
  uint8_t *loader = mmap(NULL, out_size, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  int result;

  if (loader == MAP_FAILED) {
    say(STUB_TAG "cannot map the loader buffer\n");

    return -1;
  }

  result = unpack(_binary_elfldr_elf_xz_start, in_size, loader, out_size);

  if (result) {
    say(STUB_TAG "loader unpack failed, code %d\n", result);
    munmap(loader, out_size);

    return -1;
  }

  result = elfx_exec(loader);
  munmap(loader, out_size);

  return result;
}
#endif

static int send_all(int fd, const uint8_t *data, size_t size) {
  size_t sent = 0;

  while (sent < size) {
    ssize_t count = send(fd, data + sent, size - sent, 0);

    if (count < 0 && errno == EINTR)
      continue;

    if (count <= 0)
      return -1;

    sent += (size_t)count;
  }

  return 0;
}

int main(void) {
  size_t in_size =
      (size_t)(_binary_nexHEN_elf_xz_end - _binary_nexHEN_elf_xz_start);
  size_t out_size = UNPACKED_ELF_SIZE;
  uint8_t *elf = mmap(NULL, out_size, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  int result;
  int fd;

  say(STUB_TAG PLATFORM_NAME ", packed bytes %zu\n", in_size);

  if (elf == MAP_FAILED) {
    say(STUB_TAG "cannot map the unpack buffer\n");

    return 1;
  }

  result = unpack(_binary_nexHEN_elf_xz_start, in_size, elf, out_size);

  if (result) {
    say(STUB_TAG "unpack failed, code %d\n", result);
    munmap(elf, out_size);

    return 1;
  }

  say(STUB_TAG "unpacked bytes %zu\n", out_size);

  fd = connect_loader(CONNECT_ATTEMPTS);

#ifdef __ORBIS__
  if (fd < 0) {
    say(STUB_TAG "no loader on port %d, starting one\n", ELFLDR_PORT);

    if (!start_loader())
      fd = connect_loader(LOADER_ATTEMPTS);

    if (fd >= 0)
      mark_stub_loader(elf, out_size);
  }
#endif

  if (fd < 0) {
    say(STUB_TAG "cannot reach the ELF loader on port %d\n", ELFLDR_PORT);
    munmap(elf, out_size);

    return 1;
  }

  result = send_all(fd, elf, out_size);

  shutdown(fd, SHUT_WR);
  close(fd);
  munmap(elf, out_size);

  say(STUB_TAG "%s\n", result ? "send failed" : "handed to the loader");

  return result ? 1 : 0;
}
