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
#include <stdint.h>
#include <sys/types.h>

#define MIN_HOOK_LENGTH 14
#define MAX_HOOK_LENGTH 32

struct persistent_hook_t {
  uint64_t address;
  uint8_t original_bytes[MAX_HOOK_LENGTH];
  size_t hook_len;
};

struct registry_header_t {
  pid_t session_pid;
  size_t hook_count;
};

#ifdef __ORBIS__

struct detour_hook {
  struct persistent_hook_t original;
  uintptr_t destination;
  uintptr_t trampoline;
  uint32_t installed;
};

struct code_patch {
  struct persistent_hook_t original;
  uint8_t replacement[MAX_HOOK_LENGTH];
  uint32_t installed;
};

#ifdef __cplusplus
extern "C" {
#endif

uintptr_t detour_function(pid_t pid, struct detour_hook *hook);
int commit_detour(pid_t pid, struct detour_hook *hook);
int restore_detour(pid_t pid, struct detour_hook *hook);
int release_detour(pid_t pid, struct detour_hook *hook);
int prepare_patch(pid_t pid, struct code_patch *patch);
int commit_patch(pid_t pid, struct code_patch *patch);
int restore_patch(pid_t pid, struct code_patch *patch);
int record_patch(pid_t pid, uintptr_t address, size_t length,
                 const uint8_t *original);

#ifdef __cplusplus
}
#endif

#endif

#ifdef __PROSPERO__

extern bool has_hv_bypass;

#define PROT_RWX (PROT_READ | PROT_WRITE | PROT_EXEC)

#ifdef __cplusplus
void *detour_function(uint64_t address, void *destination);
void restore_hooks();
#endif

#endif
