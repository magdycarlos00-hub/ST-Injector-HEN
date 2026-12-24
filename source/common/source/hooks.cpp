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

#include "hooks.h"
#include "globals.h"
#include "log.h"
#include "process.h"
#include "system.h"
#include "system_includes.h"

#include "hde64.h"

#include <sys/param.h>

#ifdef __ORBIS__

static_assert(MIN_HOOK_LENGTH == 14, "jump encodings assume 14 bytes");

static void write_jump(uint8_t *p, uint64_t destination) {
  const uint8_t op[] = {0xff, 0x25, 0, 0, 0, 0};

  memcpy(p, op, sizeof(op));
  memcpy(p + 6, &destination, sizeof(destination));
}

static constexpr size_t SHORT_JUMP_LENGTH = 5;
static constexpr size_t RELAY_OFFSET = PAGE_SIZE - MIN_HOOK_LENGTH;

static bool relay_reachable(uintptr_t entry, uintptr_t trampoline) {
  int64_t distance = (int64_t)(trampoline + RELAY_OFFSET) -
                     (int64_t)(entry + SHORT_JUMP_LENGTH);

  return distance >= INT32_MIN && distance <= INT32_MAX;
}

static size_t calc_hook_length(const uint8_t *code,
                               size_t minimum = MIN_HOOK_LENGTH) {
  size_t size = 0;

  while (size < minimum) {
    hde64s hs;
    uint32_t len = hde64_disasm(code + size, &hs);

    if (!len || (hs.flags & F_ERROR) || size + len > MAX_HOOK_LENGTH)
      return 0;

    bool rip_relative =
        (hs.flags & F_MODRM) && hs.modrm_mod == 0 && hs.modrm_rm == 5;

    if (rip_relative || (hs.flags & F_RELATIVE) || hs.opcode == 0xc3 ||
        hs.opcode == 0xc2 || hs.opcode == 0xff)
      return 0;

    size += len;
  }

  return size;
}

static bool absolute_jump(const uint8_t *code) {
  static const uint8_t op[] = {0xff, 0x25, 0, 0, 0, 0};

  return !memcmp(code, op, sizeof(op));
}

static size_t chained_length(const uint8_t *code) {
  if (absolute_jump(code))
    return MIN_HOOK_LENGTH;

  return code[0] == 0xe9 ? SHORT_JUMP_LENGTH : 0;
}

static size_t build_trampoline(uint8_t *out, const uint8_t *code, size_t length,
                               uintptr_t address) {
  if (chained_length(code) == length) {
    if (absolute_jump(code)) {
      memcpy(out, code, MIN_HOOK_LENGTH);
      return MIN_HOOK_LENGTH;
    }

    int32_t distance;

    memcpy(&distance, code + 1, sizeof(distance));
    write_jump(out, address + SHORT_JUMP_LENGTH + (int64_t)distance);

    return MIN_HOOK_LENGTH;
  }

  if (calc_hook_length(code, length) != length) {
    errno = ENOTSUP;
    return 0;
  }

  memcpy(out, code, length);
  write_jump(out + length, address + length);

  return length + MIN_HOOK_LENGTH;
}

static_assert(sizeof(registry_header_t) == 16, "registry header ABI");
static_assert(sizeof(persistent_hook_t) == 48, "hook record ABI");
static constexpr size_t MAX_REGISTERED_HOOKS = 256;

static bool load_registry(pid_t pid, std::string &path,
                          std::vector<persistent_hook_t> &records) {
  std::string tid = proc_tid(pid);

  if (pid <= 0 || tid.empty() || tid.size() > 16 ||
      tid.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") !=
          std::string::npos) {
    errno = EINVAL;
    return false;
  }

  hen_tmp_prepare();
  path = SYS_TMP "hooks_" + tid + ".bin";
  records.clear();

  FILE *file = fopen(path.c_str(), "rb");

  if (!file)
    return errno == ENOENT;

  registry_header_t header{};

  struct stat st {};

  bool ok = !fstat(fileno(file), &st) && S_ISREG(st.st_mode) &&
            st.st_size >= (off_t)sizeof(header) &&
            fread(&header, sizeof(header), 1, file) == 1;

  if (ok && header.session_pid != pid) {
    fclose(file);
    return true;
  }

  ok = ok && header.hook_count <= MAX_REGISTERED_HOOKS &&
       st.st_size == (off_t)(sizeof(header) +
                             header.hook_count * sizeof(persistent_hook_t));

  if (ok) {
    records.resize(header.hook_count);
    ok = records.empty() || fread(records.data(), sizeof(persistent_hook_t),
                                  records.size(), file) == records.size();
  }

  fclose(file);

  for (size_t i = 0; ok && i < records.size(); ++i) {
    const auto &record = records[i];

    ok =
        record.address && record.hook_len && record.hook_len <= MAX_HOOK_LENGTH;

    for (size_t j = 0; ok && j < i; ++j)
      ok = records[j].address != record.address;
  }

  if (!ok) {
    records.clear();
    errno = EINVAL;
  }

  return ok;
}

static void undo_kstuff_stub(pid_t pid, uint64_t address) {
  static constexpr uint8_t stub[] = {0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3};
  std::string path;
  std::vector<persistent_hook_t> records;

  if (!load_registry(pid, path, records))
    return;

  for (const auto &record : records) {
    uint8_t current[sizeof(stub)];

    if (record.address != address || record.hook_len != sizeof(stub) ||
        pt_copyout(pid, address, current, sizeof(stub)) ||
        memcmp(current, stub, sizeof(stub)) ||
        pt_copyin(pid, record.original_bytes, address, sizeof(stub)))
      continue;

    hen_log(INFO,
            "[Hook] 0x%lx in pid=%d held ps4-kstuff's stub; restored its "
            "original bytes to hook it",
            (unsigned long)address, (int)pid);
    return;
  }
}

static bool register_original(pid_t pid, persistent_hook_t &original) {
  std::string path;
  std::vector<persistent_hook_t> records;

  if (!load_registry(pid, path, records)) {
    int error = errno;

    hen_log(ERROR, "[Hook] Cannot read registry for pid=%d: errno=%d", pid,
            error);
    errno = error;

    return false;
  }

  bool replaced = false;

  for (auto &record : records) {
    if (record.address != original.address)
      continue;

    uint8_t current[MAX_HOOK_LENGTH];
    size_t shared = record.hook_len < original.hook_len ? record.hook_len
                                                        : original.hook_len;

    if (memcmp(record.original_bytes, original.original_bytes, shared) ||
        pt_copyout(pid, record.address, current, record.hook_len) ||
        memcmp(current, record.original_bytes, record.hook_len)) {
      hen_log(WARN,
              "[Hook] 0x%lx in pid=%d does not hold the bytes recorded for it; "
              "refusing to hook it",
              (unsigned long)record.address, (int)pid);
      errno = EBUSY;
      return false;
    }

    if (record.hook_len == original.hook_len) {
      original = record;
      return true;
    }

    record = original;
    replaced = true;
    break;
  }

  if (!replaced && records.size() == MAX_REGISTERED_HOOKS) {
    errno = ENOSPC;
    return false;
  }

  if (!replaced)
    records.push_back(original);

  registry_header_t header{};

  header.session_pid = pid;
  header.hook_count = records.size();

  std::vector<uint8_t> bytes(sizeof(header) +
                             records.size() * sizeof(original));

  memcpy(bytes.data(), &header, sizeof(header));
  memcpy(bytes.data() + sizeof(header), records.data(),
         records.size() * sizeof(original));

  if (!write_asset(path.c_str(), bytes.data(), bytes.size(), false)) {
    int error = errno ? errno : EIO;

    hen_log(ERROR, "[Hook] Cannot save %s: errno=%d", path.c_str(), error);
    errno = error;

    return false;
  }

  return true;
}

static bool valid_hook(const detour_hook *hook) {
  return hook && hook->original.address && hook->destination &&
         hook->trampoline && hook->original.hook_len >= SHORT_JUMP_LENGTH &&
         hook->original.hook_len <= MAX_HOOK_LENGTH &&
         (hook->original.hook_len >= MIN_HOOK_LENGTH ||
          relay_reachable(hook->original.address, hook->trampoline));
}

static void patch_bytes(const detour_hook *hook, uint8_t *bytes) {
  memset(bytes, 0x90, MAX_HOOK_LENGTH);

  if (hook->original.hook_len < MIN_HOOK_LENGTH) {
    bytes[0] = 0xe9;

    int32_t distance = (int32_t)((int64_t)(hook->trampoline + RELAY_OFFSET) -
                                 (int64_t)(hook->original.address + 5));

    memcpy(bytes + 1, &distance, sizeof(distance));
  } else {
    write_jump(bytes, hook->destination);
  }
}

uintptr_t detour_function(pid_t pid, detour_hook *hook) {
  if (!hook || !hook->original.address || !hook->destination ||
      hook->trampoline || hook->installed) {
    errno = EINVAL;
    return 0;
  }

  uint8_t code[MAX_HOOK_LENGTH + MIN_HOOK_LENGTH]{};

  undo_kstuff_stub(pid, hook->original.address);

  if (pt_copyout(pid, hook->original.address, code, MAX_HOOK_LENGTH)) {
    hen_log(ERROR, "[Hook] Cannot read code at 0x%lx in pid=%d: errno=%d",
            (unsigned long)hook->original.address, (int)pid, errno);
    return 0;
  }

  size_t length = calc_hook_length(code);

  if (!length)
    length = calc_hook_length(code, SHORT_JUMP_LENGTH);

  if (!length)
    length = chained_length(code);

  if (!length) {
    char bytes[3 * MAX_HOOK_LENGTH + 1]{};

    for (size_t i = 0; i < MAX_HOOK_LENGTH; ++i)
      snprintf(bytes + i * 3, 4, "%02x ", code[i]);

    hen_log(WARN, "[Hook] Unsupported prologue at 0x%lx: %s",
            (unsigned long)hook->original.address, bytes);
    errno = ENOTSUP;

    return 0;
  }

  hook->original.hook_len = length;
  memset(hook->original.original_bytes, 0, MAX_HOOK_LENGTH);
  memcpy(hook->original.original_bytes, code, length);

  if (!register_original(pid, hook->original))
    return 0;

  memcpy(code, hook->original.original_bytes, length);

  uint8_t relocated[MAX_HOOK_LENGTH + MIN_HOOK_LENGTH]{};
  size_t relocated_size =
      build_trampoline(relocated, code, length, hook->original.address);

  if (!relocated_size)
    return 0;

  intptr_t memory = pt_mmap(pid, 0, PAGE_SIZE, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

  if (memory == -1)
    return 0;

  if (length < MIN_HOOK_LENGTH &&
      !relay_reachable(hook->original.address, memory)) {
    if (pt_munmap(pid, memory, PAGE_SIZE))
      return 0;

    memory = -1;

    uintptr_t page = hook->original.address & ~(uintptr_t)(PAGE_SIZE - 1);

    for (unsigned i = 1; i <= 15 && memory == -1; ++i) {
      for (int direction : {1, -1}) {
        int64_t hint = (int64_t)page + direction * (int64_t)i * 0x8000000;

        if (hint <= 0)
          continue;

        intptr_t candidate =
            pt_mmap(pid, hint, PAGE_SIZE, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

        if (candidate == -1)
          continue;

        if (relay_reachable(hook->original.address, candidate)) {
          memory = candidate;
          break;
        }

        if (pt_munmap(pid, candidate, PAGE_SIZE))
          return 0;
      }
    }

    if (memory == -1) {
      errno = ENOMEM;
      return 0;
    }
  }

  hook->trampoline = memory;

  uint8_t relay[MIN_HOOK_LENGTH];

  write_jump(relay, hook->destination);

  if (pt_copyin(pid, relocated, memory, relocated_size) ||
      (length < MIN_HOOK_LENGTH &&
       pt_copyin(pid, relay, memory + RELAY_OFFSET, sizeof(relay))) ||
      pt_mprotect(pid, memory, PAGE_SIZE, PROT_READ | PROT_EXEC)) {
    int error = errno;

    release_detour(pid, hook);
    errno = error;

    return 0;
  }

  return hook->trampoline;
}

int commit_detour(pid_t pid, detour_hook *hook) {
  if (!valid_hook(hook) || hook->installed) {
    errno = EINVAL;
    return -1;
  }

  uint8_t current[MAX_HOOK_LENGTH], patch[MAX_HOOK_LENGTH];
  size_t length = hook->original.hook_len;

  if (pt_copyout(pid, hook->original.address, current, length))
    return -1;

  if (memcmp(current, hook->original.original_bytes, length)) {
    hen_log(WARN,
            "[Hook] 0x%lx in pid=%d changed since it was prepared; not "
            "patching it",
            (unsigned long)hook->original.address, (int)pid);
    errno = EBUSY;
    return -1;
  }

  patch_bytes(hook, patch);

  hook->installed = 1;

  if (!pt_copyin(pid, patch, hook->original.address, length) &&
      !pt_copyout(pid, hook->original.address, current, length) &&
      !memcmp(current, patch, length))
    return 0;

  int error = errno ? errno : EIO;

  if (!pt_copyin(pid, hook->original.original_bytes, hook->original.address,
                 length) &&
      !pt_copyout(pid, hook->original.address, current, length) &&
      !memcmp(current, hook->original.original_bytes, length))
    hook->installed = 0;

  hen_log(ERROR,
          "[Hook] Writing the jump at 0x%lx in pid=%d failed: errno=%d; the "
          "original bytes were %s",
          (unsigned long)hook->original.address, (int)pid, error,
          hook->installed ? "not restored" : "restored");
  errno = error;

  return -1;
}

int restore_detour(pid_t pid, detour_hook *hook) {
  if (!valid_hook(hook)) {
    errno = EINVAL;
    return -1;
  }

  uint8_t current[MAX_HOOK_LENGTH], patch[MAX_HOOK_LENGTH];
  size_t length = hook->original.hook_len;

  if (pt_copyout(pid, hook->original.address, current, length))
    return -1;

  if (!memcmp(current, hook->original.original_bytes, length)) {
    hook->installed = 0;
    return 0;
  }

  patch_bytes(hook, patch);

  if (memcmp(current, patch, length)) {
    errno = EBUSY;
    return -1;
  }

  if (pt_copyin(pid, hook->original.original_bytes, hook->original.address,
                length) ||
      pt_copyout(pid, hook->original.address, current, length))
    return -1;

  if (memcmp(current, hook->original.original_bytes, length)) {
    errno = EIO;
    return -1;
  }

  hook->installed = 0;

  return 0;
}

int release_detour(pid_t pid, detour_hook *hook) {
  if (!hook || hook->installed) {
    errno = EBUSY;
    return -1;
  }

  if (hook->trampoline && pt_munmap(pid, hook->trampoline, PAGE_SIZE))
    return -1;

  hook->trampoline = 0;

  return 0;
}

int prepare_patch(pid_t pid, code_patch *patch) {
  if (!patch || !patch->original.address || !patch->original.hook_len ||
      patch->original.hook_len > MAX_HOOK_LENGTH || patch->installed) {
    errno = EINVAL;
    return -1;
  }

  memset(patch->original.original_bytes, 0, MAX_HOOK_LENGTH);
  undo_kstuff_stub(pid, patch->original.address);

  if (pt_copyout(pid, patch->original.address, patch->original.original_bytes,
                 patch->original.hook_len))
    return -1;

  return register_original(pid, patch->original) ? 0 : -1;
}

int restore_patch(pid_t pid, code_patch *patch) {
  if (!patch || !patch->original.address || !patch->original.hook_len ||
      patch->original.hook_len > MAX_HOOK_LENGTH) {
    errno = EINVAL;
    return -1;
  }

  uint8_t current[MAX_HOOK_LENGTH];
  size_t length = patch->original.hook_len;

  if (pt_copyout(pid, patch->original.address, current, length))
    return -1;

  if (!memcmp(current, patch->original.original_bytes, length)) {
    patch->installed = 0;
    return 0;
  }

  if (memcmp(current, patch->replacement, length)) {
    errno = EBUSY;
    return -1;
  }

  if (pt_copyin(pid, patch->original.original_bytes, patch->original.address,
                length) ||
      pt_copyout(pid, patch->original.address, current, length))
    return -1;

  if (memcmp(current, patch->original.original_bytes, length)) {
    errno = EIO;
    return -1;
  }

  patch->installed = 0;

  return 0;
}

int commit_patch(pid_t pid, code_patch *patch) {
  if (!patch || !patch->original.address || !patch->original.hook_len ||
      patch->original.hook_len > MAX_HOOK_LENGTH || patch->installed) {
    errno = EINVAL;
    return -1;
  }

  uint8_t current[MAX_HOOK_LENGTH];
  size_t length = patch->original.hook_len;

  if (pt_copyout(pid, patch->original.address, current, length))
    return -1;

  if (memcmp(current, patch->original.original_bytes, length)) {
    errno = EBUSY;
    return -1;
  }

  patch->installed = 1;

  if (!pt_copyin(pid, patch->replacement, patch->original.address, length) &&
      !pt_copyout(pid, patch->original.address, current, length) &&
      !memcmp(current, patch->replacement, length))
    return 0;

  int error = errno ? errno : EIO;

  if (!pt_copyin(pid, patch->original.original_bytes, patch->original.address,
                 length) &&
      !pt_copyout(pid, patch->original.address, current, length) &&
      !memcmp(current, patch->original.original_bytes, length))
    patch->installed = 0;

  errno = error;

  return -1;
}

int record_patch(pid_t pid, uintptr_t address, size_t length,
                 const uint8_t *original) {
  if (!address || !length || length > MAX_HOOK_LENGTH || !original) {
    errno = EINVAL;
    return -1;
  }

  persistent_hook_t record{};

  record.address = address;
  record.hook_len = length;
  memcpy(record.original_bytes, original, length);

  return register_original(pid, record) ? 0 : -1;
}

#endif

#ifdef __PROSPERO__

bool has_hv_bypass = false;

static bool make_rwx(uint64_t addr, size_t length) {
  uint64_t page = addr & ~(PAGE_SIZE - 1);
  size_t size = ((addr + length - page + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1));

  if (has_hv_bypass && sceKernelMprotect((void *)page, size, PROT_RWX) == 0)
    return true;

  if (kernel_mprotect(getpid(), page, size, PROT_RWX) == 0)
    return true;

  return !has_hv_bypass && sceKernelMprotect((void *)page, size, PROT_RWX) == 0;
}

static std::vector<persistent_hook_t> g_hook_registry;
static bool g_registry_loaded = false;

static std::string get_registry_path() {
  std::string tid = proc_tid(getpid());

  return SYS_TMP "hooks_" + tid + ".bin";
}

static_assert(MIN_HOOK_LENGTH == 14, "jump encodings assume 14 bytes");

static size_t emit_jump(uint8_t *out, uint64_t destination) {
  const uint8_t op[] = {0xff, 0x25, 0, 0, 0, 0};

  memcpy(out, op, sizeof(op));
  memcpy(out + 6, &destination, sizeof(destination));

  return MIN_HOOK_LENGTH;
}

static void write_jump(uint64_t address, uint64_t destination) {
  make_rwx(address, MIN_HOOK_LENGTH);
  emit_jump((uint8_t *)address, destination);
}

static inline size_t calc_hook_length(uint64_t address) {
  size_t size = 0;

  while (size < MIN_HOOK_LENGTH) {
    make_rwx(address + size, 16);

    hde64s hs;
    uint32_t len = hde64_disasm((void *)(address + size), &hs);

    if (hs.flags & F_ERROR || len == 0)
      return 0;

    size += len;
  }

  return size;
}

static bool near(uint64_t from, uint64_t to, int64_t range = INT32_MAX) {
  int64_t distance = (int64_t)to - (int64_t)from;

  return distance >= -range && distance <= range;
}

static size_t relocate_code(uint8_t *out, const uint8_t *code, size_t length,
                            uint64_t address) {
  size_t written = 0;

  for (size_t off = 0; off < length;) {
    hde64s hs;
    uint32_t len = hde64_disasm(code + off, &hs);

    if ((hs.flags & F_ERROR) || !len || off + len > length)
      return 0;

    const uint8_t *insn = code + off;
    const uint64_t next = address + off + len;
    uint8_t *dst = out + written;
    bool rip_relative =
        (hs.flags & F_MODRM) && hs.modrm_mod == 0 && hs.modrm_rm == 5;

    if (hs.flags & F_RELATIVE) {
      int64_t displacement =
          (hs.flags & F_IMM8) ? (int8_t)hs.imm.imm8 : (int32_t)hs.imm.imm32;
      uint64_t target = next + displacement;

      if (target >= address && target < address + length)
        return 0;

      if (hs.opcode == 0xe8) {
        const uint8_t op[] = {0xff, 0x15, 0x02, 0, 0, 0, 0xeb, 0x08};

        memcpy(dst, op, sizeof(op));
        memcpy(dst + sizeof(op), &target, sizeof(target));
        written += sizeof(op) + sizeof(target);
      } else if (hs.opcode == 0xe9 || hs.opcode == 0xeb) {
        written += emit_jump(dst, target);
      } else if (hs.opcode >= 0x70 && hs.opcode <= 0x7f) {
        dst[0] = hs.opcode ^ 1;
        dst[1] = MIN_HOOK_LENGTH;
        written += 2 + emit_jump(dst + 2, target);
      } else if (hs.opcode == 0x0f && hs.opcode2 >= 0x80 &&
                 hs.opcode2 <= 0x8f) {
        dst[0] = (uint8_t)(0x70 | (hs.opcode2 & 0x0f)) ^ 1;
        dst[1] = MIN_HOOK_LENGTH;
        written += 2 + emit_jump(dst + 2, target);
      } else {
        return 0;
      }
    } else if (rip_relative) {
      const size_t immediate = (hs.flags & F_IMM64)   ? 8
                               : (hs.flags & F_IMM32) ? 4
                               : (hs.flags & F_IMM16) ? 2
                               : (hs.flags & F_IMM8)  ? 1
                                                      : 0;
      const size_t disp_at = len - immediate - 4;
      int32_t disp;

      memcpy(&disp, insn + disp_at, sizeof(disp));

      const uint64_t target = next + (int64_t)disp;
      const uint64_t moved = (uint64_t)dst + len;

      if (!near(moved, target))
        return 0;

      memcpy(dst, insn, len);

      const int32_t fixed = (int32_t)((int64_t)target - (int64_t)moved);

      memcpy(dst + disp_at, &fixed, sizeof(fixed));
      written += len;
    } else {
      memcpy(dst, insn, len);
      written += len;
    }

    off += len;
  }

  return written + emit_jump(out + written, address + length);
}

static void load_registry() {
  std::string path = get_registry_path();
  FILE *f = fopen(path.c_str(), "rb");

  if (!f) {
    g_registry_loaded = true;
    return;
  }

  registry_header_t header;

  if (fread(&header, sizeof(registry_header_t), 1, f) != 1) {
    fclose(f);
    g_registry_loaded = true;
    return;
  }

  if (header.session_pid != getpid()) {
    hen_log(INFO, "[HOOK] Discarding %s: it belongs to pid %d, this is pid %d",
            path.c_str(), (int)header.session_pid, (int)getpid());
    fclose(f);
    remove(path.c_str());
    g_registry_loaded = true;

    return;
  }

  if (header.hook_count > 0 && header.hook_count <= 256) {
    g_hook_registry.resize(header.hook_count);

    if (fread(g_hook_registry.data(), sizeof(persistent_hook_t),
              header.hook_count, f) != header.hook_count)
      g_hook_registry.clear();
  }

  fclose(f);

  std::erase_if(g_hook_registry, [](const persistent_hook_t &hook) {
    return !hook.address || !hook.hook_len || hook.hook_len > 32;
  });

  g_registry_loaded = true;
}

void restore_hooks() {
  if (!g_registry_loaded)
    load_registry();

  for (const persistent_hook_t &hook : g_hook_registry) {
    if (!hook.address || !hook.hook_len || hook.hook_len > 32 ||
        !make_rwx(hook.address, hook.hook_len))
      continue;

    memcpy((void *)hook.address, hook.original_bytes, hook.hook_len);
  }

  hen_log(INFO, "[HOOK] Restore pass done over %zu hook(s) recorded by pid %d",
          g_hook_registry.size(), (int)getpid());
}

void *detour_function(uint64_t address, void *destination) {
  if (!address || !destination)
    return NULL;

  if (!g_registry_loaded) {
    load_registry();
  }

  persistent_hook_t *entry = nullptr;

  for (auto &h : g_hook_registry) {
    if (h.address == address) {
      entry = &h;
      break;
    }
  }

  size_t hook_len;
  uint8_t clean_bytes[32];

  if (entry) {
    hook_len = entry->hook_len;
    memcpy(clean_bytes, entry->original_bytes, hook_len);
  } else {
    hook_len = calc_hook_length(address);

    if (!hook_len || hook_len > 32) {
      hen_log(WARN,
              "[HOOK] 0x%lX has a prologue that cannot be decoded (length "
              "%zu), leaving it unhooked",
              (unsigned long)address, hook_len);
      return NULL;
    }

    memcpy(clean_bytes, (void *)address, hook_len);
  }

  size_t insn_len = 0;
  size_t insn_off = hook_len;
  uint8_t *trampoline = nullptr;

  for (size_t off = 0; off < hook_len;) {
    hde64s hs;
    uint32_t len = hde64_disasm(clean_bytes + off, &hs);

    if (hs.flags & F_ERROR || len == 0)
      break;

    if (((hs.flags & F_MODRM) && hs.modrm_mod == 0 && hs.modrm_rm == 5) ||
        (hs.flags & F_RELATIVE)) {
      insn_len = len;
      insn_off = off;
      break;
    }

    off += len;
  }

  if (insn_off < hook_len) {
    char insn[3 * 15 + 1] = {};

    for (size_t i = 0; i < insn_len && i < 15; ++i)
      snprintf(insn + i * 3, 4, " %02x", clean_bytes[insn_off + i]);

    const uint64_t base = address & ~(uint64_t)(PAGE_SIZE - 1);

    for (uint64_t step = 1; step <= 512 && !trampoline; step++)
      for (int side = 0; side < 2 && !trampoline; side++) {
        uint64_t hint = side ? base + step * 0x100000 : base - step * 0x100000;
        void *page = mmap((void *)hint, PAGE_SIZE, PROT_READ | PROT_WRITE,
                          MAP_ANON | MAP_PRIVATE, -1, 0);

        if (page == MAP_FAILED)
          continue;

        if (near(address, (uint64_t)page, 0x20000000) &&
            make_rwx((uint64_t)page, PAGE_SIZE))
          trampoline = (uint8_t *)page;
        else
          munmap(page, PAGE_SIZE);
      }

    if (!trampoline ||
        !relocate_code(trampoline, clean_bytes, hook_len, address)) {
      hen_log(WARN,
              "[HOOK] 0x%lX has position-dependent code at +%lu (%s ) that "
              "cannot be relocated, leaving it unhooked",
              (unsigned long)address, (unsigned long)insn_off, insn);

      if (trampoline)
        munmap(trampoline, PAGE_SIZE);

      return NULL;
    }
  }

  if (!entry) {
    persistent_hook_t new_entry{};

    new_entry.address = address;
    new_entry.hook_len = hook_len;
    memcpy(new_entry.original_bytes, clean_bytes, hook_len);

    g_hook_registry.push_back(new_entry);

    if (FILE *registry = fopen(get_registry_path().c_str(), "wb")) {
      registry_header_t header;

      header.session_pid = getpid();
      header.hook_count = g_hook_registry.size();

      fwrite(&header, sizeof(registry_header_t), 1, registry);

      if (header.hook_count > 0)
        fwrite(g_hook_registry.data(), sizeof(persistent_hook_t),
               header.hook_count, registry);

      fclose(registry);
    }
  }

  if (!trampoline) {
    trampoline = (uint8_t *)malloc(hook_len + MIN_HOOK_LENGTH);

    if (!trampoline)
      return NULL;

    make_rwx((uint64_t)trampoline, hook_len + MIN_HOOK_LENGTH);
    memcpy(trampoline, clean_bytes, hook_len);
    write_jump((uint64_t)(trampoline + hook_len), address + hook_len);
  }

  if (!make_rwx(address, hook_len))
    hen_log(WARN,
            "[HOOK] mprotect failed at 0x%lX (hv_bypass=%d) - writing "
            "anyway, the page is usually already writable",
            (unsigned long)address, has_hv_bypass);

  uint8_t xo_jump[MIN_HOOK_LENGTH] = {0x49, 0xBB};
  const uint8_t xo_tail[] = {0x41, 0xFF, 0xE3, 0x90};
  const uint64_t xo_target = (uint64_t)destination;

  memcpy(xo_jump + 2, &xo_target, sizeof(xo_target));
  memcpy(xo_jump + 10, xo_tail, sizeof(xo_tail));
  memcpy((void *)address, xo_jump, sizeof(xo_jump));

  return (void *)trampoline;
}

#endif
