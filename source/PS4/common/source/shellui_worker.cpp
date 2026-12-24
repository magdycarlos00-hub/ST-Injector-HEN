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

#include <elf.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/thr.h>
#include <sys/time.h>
#include <sys/user.h>
#include <sys/wait.h>

#include <ps4/kernel.h>
#include <ps4/klog.h>

#include "globals.h"
#include "hooks.h"
#include "log.h"
#include "nineS.hpp"
#include "payload.h"
#include "ptrace.h"
#include "shellui.h"

static pid_t log_pid;
static uintptr_t log_context;
static uint64_t worker_options =
    SHELLUI_OPTION_OVERLAY | SHELLUI_OPTION_TITLE_IDS;
static uint32_t worker_colors[SHELLUI_COLOR_COUNT];
static uint32_t worker_fan[2];
static uint32_t worker_numbers[SHELLUI_NUMBER_COUNT];
static int game_app = -1;

static void *release_late_stop(void *argument) {
  pid_t pid = (pid_t)(intptr_t)argument;

  for (int waited = 0; waited < 12000; ++waited) {
    int status = 0;
    pid_t result = waitpid(pid, &status, WNOHANG);

    if (result == pid) {
      if (!WIFSTOPPED(status))
        break;

      int delivered = WSTOPSIG(status);

      if (delivered == SIGSTOP || delivered == SIGTRAP)
        delivered = 0;

      if (!ptrace(PT_DETACH, pid, (caddr_t)1, delivered))
        break;
    } else if (result < 0 && errno != EINTR) {
      break;
    }

    usleep(50000);
  }

  return nullptr;
}

static void late_stop(pid_t pid) {
  pthread_t thread;

  if (pthread_create(&thread, nullptr, release_late_stop,
                     (void *)(intptr_t)pid)) {
    release_late_stop((void *)(intptr_t)pid);
    return;
  }

  pthread_detach(thread);
}

static int attach_shell(pid_t pid) {
  if (!pt_attach(pid))
    return 0;

  int error = errno;

  if (error == ETIMEDOUT) {
    hen_log(WARN,
            "[Inject] SceShellUI (pid %d) did not stop in time; releasing it "
            "in the background when the stop arrives",
            (int)pid);
    late_stop(pid);
  }

  errno = error;

  return -1;
}

static int detach_shell(pid_t pid) {
  if (!pt_detach(pid, 0))
    return 0;

  int error = errno;

  late_stop(pid);
  errno = error;

  return -1;
}

static int read_shell(pid_t pid, uintptr_t address, void *buffer, size_t size) {
  if (attach_shell(pid))
    return -1;

  int result = pt_copyout(pid, address, buffer, size);
  int error = errno;

  if (detach_shell(pid))
    return -1;

  errno = error;

  return result;
}

static int write_shell(pid_t pid, const void *buffer, uintptr_t address,
                       size_t size) {
  if (attach_shell(pid))
    return -1;

  int result = pt_copyin(pid, buffer, address, size);
  int error = errno;

  if (detach_shell(pid))
    return -1;

  errno = error;

  return result;
}

static ssize_t guard_exchange(const void *request, size_t request_size,
                              void *reply, size_t reply_size) {
  int fd = socket(AF_INET, SOCK_DGRAM, 0);

  if (fd < 0)
    return -1;

  struct timeval timeout = {0, 300000};

  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

  struct sockaddr_in address = {};

  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = htons(SHELLUI_GUARD_PORT);

  ssize_t received = -1;

  if (!connect(fd, (struct sockaddr *)&address, sizeof(address)) &&
      send(fd, request, request_size, 0) == (ssize_t)request_size) {
    if (!reply)
      received = 0;
    else
      received = recv(fd, reply, reply_size, 0);
  }

  close(fd);

  return received;
}

static bool query_logs(uint32_t &pending, int &app) {
  uint32_t command = SHELLUI_LOGS_MAGIC;
  struct shellui_logs_reply reply = {};

  if (guard_exchange(&command, sizeof(command), &reply, sizeof(reply)) !=
      (ssize_t)sizeof(reply))
    return false;

  pending = reply.pending;
  app = reply.game_app;

  return true;
}

static int guard_set(uint32_t kind, const uint32_t *values, size_t count) {
  struct shellui_set_request request = {SHELLUI_SET_MAGIC, kind, {0}};

  if (count > SHELLUI_COLOR_COUNT)
    return -1;

  memcpy(request.values, values, count * sizeof(uint32_t));

  return guard_exchange(&request, sizeof(request), nullptr, 0) < 0 ? -1 : 0;
}

void worker_forget(void) {
  log_pid = 0;
  log_context = 0;
  game_app = -1;
}

int worker_adopt(pid_t pid, uintptr_t context) {
  struct shellui_context c;

  if (!context || read_shell(pid, context, &c, sizeof(c)) ||
      c.magic != SHELLUI_CONTEXT_MAGIC || c.ready != 3 || c.ui_stop ||
      !c.ui_installed || c.log_write - c.log_read > SHELLUI_LOG_SIZE) {
    errno = EINVAL;
    return -1;
  }

  log_pid = pid;
  log_context = context;
  worker_options = c.ui_options;

  for (unsigned i = 0; i < SHELLUI_COLOR_COUNT; ++i)
    worker_colors[i] = c.overlay_colors[i];

  game_app = c.game_app;
  worker_fan[0] = c.fan_target;
  worker_fan[1] = c.fan_stock;

  for (unsigned i = 0; i < SHELLUI_NUMBER_COUNT; ++i)
    worker_numbers[i] = c.numbers[i];

  return 0;
}

int worker_game_app(void) { return game_app; }

void worker_publish_fps(int app, uint32_t centihz, uint32_t second) {
  if (!log_context)
    return;

  struct shellui_fps_request request = {SHELLUI_FPS_MAGIC, app, centihz,
                                        second};

  guard_exchange(&request, sizeof(request), nullptr, 0);
}

void worker_set_options(uint64_t options) {
  if (options == worker_options)
    return;

  uint32_t values[2] = {(uint32_t)options, (uint32_t)(options >> 32)};

  if (!log_context || !guard_set(SHELLUI_SET_OPTIONS, values, 2))
    worker_options = options;
}

void worker_set_colors(const uint32_t *colors) {
  if (!colors || !memcmp(colors, worker_colors, sizeof(worker_colors)))
    return;

  if (!log_context ||
      !guard_set(SHELLUI_SET_COLORS, colors, SHELLUI_COLOR_COUNT))
    memcpy(worker_colors, colors, sizeof(worker_colors));
}

void worker_set_fan(uint32_t target, uint32_t stock) {
  uint32_t values[2] = {target, stock};

  if (!memcmp(values, worker_fan, sizeof(values)))
    return;

  if (!log_context || !guard_set(SHELLUI_SET_FAN, values, 2))
    memcpy(worker_fan, values, sizeof(values));
}

void worker_set_numbers(const uint32_t *numbers) {
  if (!numbers || !memcmp(numbers, worker_numbers, sizeof(worker_numbers)))
    return;

  if (!log_context ||
      !guard_set(SHELLUI_SET_NUMBERS, numbers, SHELLUI_NUMBER_COUNT))
    memcpy(worker_numbers, numbers, sizeof(worker_numbers));
}

static uint32_t append_log(int fd, const char *text, uint32_t size) {
  uint32_t written = 0;

  while (written < size) {
    ssize_t n = write(fd, text + written, size - written);

    if (n < 0 && errno == EINTR)
      continue;

    if (n <= 0)
      break;

    written += n;
  }

  return written;
}

static void drain_logs(void) {
  struct shellui_context c;
  char text[SHELLUI_LOG_SIZE];
  uint32_t position = 0, available = 0, first;

  if (!log_context || attach_shell(log_pid)) {
    game_app = -1;
    return;
  }

  if (pt_copyout(log_pid, log_context, &c, sizeof(c)) ||
      c.magic != SHELLUI_CONTEXT_MAGIC ||
      c.log_write - c.log_read > SHELLUI_LOG_SIZE) {
    game_app = -1;
    detach_shell(log_pid);
    return;
  }

  game_app = c.game_app;
  position = c.log_read;
  available = c.log_write - position;
  first = SHELLUI_LOG_SIZE - position % SHELLUI_LOG_SIZE;

  if (first > available)
    first = available;

  if (available && (pt_copyout(log_pid,
                               log_context + SHELLUI_LOG_OFFSET +
                                   position % SHELLUI_LOG_SIZE,
                               text, first) ||
                    (first < available &&
                     pt_copyout(log_pid, log_context + SHELLUI_LOG_OFFSET,
                                text + first, available - first))))
    available = 0;

  if (detach_shell(log_pid) || !available)
    return;

  int fd = open(HEN_DIRECTORY "logs/shellui.txt", O_WRONLY | O_APPEND | O_CREAT,
                0644);

  if (fd < 0)
    return;

  position += append_log(fd, text, available);
  fsync(fd);
  close(fd);
  write_shell(log_pid, &position,
              log_context + offsetof(struct shellui_context, log_read),
              sizeof(position));
}

void worker_flush_logs(void) {
  uint32_t pending = 0;
  int app = -1;

  if (!log_context) {
    game_app = -1;
    return;
  }

  if (!query_logs(pending, app))
    return;

  game_app = app;

  if (!pending)
    return;

  int fd = -1;

  for (unsigned rounds = 0; rounds < 64; ++rounds) {
    struct shellui_logs_read_request request = {SHELLUI_LOGS_READ_MAGIC,
                                                SHELLUI_LOG_CHUNK};
    struct shellui_logs_read_reply reply = {};
    ssize_t size =
        guard_exchange(&request, sizeof(request), &reply, sizeof(reply));

    if (size < (ssize_t)sizeof(reply.length) || !reply.length ||
        reply.length > SHELLUI_LOG_CHUNK ||
        size != (ssize_t)(sizeof(reply.length) + reply.length))
      break;

    if (fd < 0)
      fd = open(HEN_DIRECTORY "logs/shellui.txt", O_WRONLY | O_APPEND | O_CREAT,
                0644);

    if (fd < 0)
      break;

    if (append_log(fd, reply.text, reply.length) < reply.length)
      break;
  }

  if (fd >= 0) {
    fsync(fd);
    close(fd);
  }
}

static_assert(sizeof(struct shellui_context) <= 0x400,
              "bootstrap context overlaps thr_param");
static_assert(SHELLUI_FEATURE_OFFSET +
                      SHELLUI_FEATURE_MAX * sizeof(struct shellui_feature) <=
                  0x4000,
              "feature records overlap the bootstrap stack");

static int read_features(pid_t pid, uintptr_t address,
                         const struct shellui_context *c,
                         struct shellui_feature *features) {
  if (!c->feature_version && !c->feature_count)
    return 0;

  if (c->feature_version != SHELLUI_FEATURE_VERSION ||
      c->feature_count > SHELLUI_FEATURE_MAX) {
    errno = EINVAL;
    return -1;
  }

  if (pt_copyout(pid, address + SHELLUI_FEATURE_OFFSET, features,
                 c->feature_count * sizeof(*features)))
    return -1;

  for (unsigned i = 0; i < c->feature_count; ++i) {
    struct shellui_feature *f = &features[i];

    if ((f->kind != 1 && f->kind != 2) || !f->code.patch.original.address ||
        (f->kind == 1 &&
         (f->code.hook.destination < c->image ||
          f->code.hook.destination >= c->image + c->image_size)) ||
        (f->kind == 2 && (!f->code.patch.original.hook_len ||
                          f->code.patch.original.hook_len > MAX_HOOK_LENGTH))) {
      errno = EINVAL;
      return -1;
    }
  }

  return 0;
}

static int write_feature(pid_t pid, uintptr_t address, unsigned index,
                         const struct shellui_feature *feature) {
  return pt_copyin(pid, feature,
                   address + SHELLUI_FEATURE_OFFSET + index * sizeof(*feature),
                   sizeof(*feature));
}

static int restore_features(pid_t pid, uintptr_t address,
                            const struct shellui_context *c) {
  struct shellui_feature features[SHELLUI_FEATURE_MAX] = {};

  if (read_features(pid, address, c, features))
    return -1;

  for (unsigned i = c->feature_count; i-- > 0;) {
    struct shellui_feature *f = &features[i];
    int active =
        f->kind == 1 ? f->code.hook.installed : f->code.patch.installed;

    if (!active)
      continue;

    if ((f->kind == 1 ? restore_detour(pid, &f->code.hook)
                      : restore_patch(pid, &f->code.patch)) ||
        write_feature(pid, address, i, f))
      return -1;
  }

  return 0;
}

static int release_features(pid_t pid, uintptr_t address,
                            const struct shellui_context *c) {
  struct shellui_feature features[SHELLUI_FEATURE_MAX] = {};

  if (read_features(pid, address, c, features))
    return -1;

  for (unsigned i = 0; i < c->feature_count; ++i) {
    struct shellui_feature *f = &features[i];

    if (f->kind == 2) {
      if (f->code.patch.installed)
        return -1;

      continue;
    }

    if (release_detour(pid, &f->code.hook) || write_feature(pid, address, i, f))
      return -1;
  }

  return 0;
}

static int install_features(pid_t pid, uintptr_t address,
                            const struct shellui_context *c) {
  struct shellui_feature features[SHELLUI_FEATURE_MAX] = {};

  if (read_features(pid, address, c, features))
    return -1;

  for (unsigned i = 0; i < c->feature_count; ++i) {
    struct shellui_feature *f = &features[i];
    int prepared = f->kind == 1 ? (detour_function(pid, &f->code.hook) ? 0 : -1)
                                : prepare_patch(pid, &f->code.patch);

    if (prepared) {
      LOG_PRINTF("[Mono] Feature %u preparation failed: errno=%d\n", i, errno);

      if (f->kind == 1 && f->code.hook.trampoline)
        write_feature(pid, address, i, f);

      return -1;
    }

    if (write_feature(pid, address, i, f))
      return -1;
  }

  for (unsigned i = 0; i < c->feature_count; ++i) {
    struct shellui_feature *f = &features[i];

    if (f->kind == 1)
      f->code.hook.installed = 1;
    else
      f->code.patch.installed = 1;

    if (write_feature(pid, address, i, f))
      return -1;

    if (f->kind == 1)
      f->code.hook.installed = 0;
    else
      f->code.patch.installed = 0;

    if (f->kind == 1 ? commit_detour(pid, &f->code.hook)
                     : commit_patch(pid, &f->code.patch)) {
      LOG_PRINTF("[Mono] Feature %u patch failed: errno=%d\n", i, errno);
      return -1;
    }
  }

  return 0;
}

static const char *ui_wait_reason = "not checked";
static unsigned ui_wait_threads;

static int ui_wait(const char *reason, unsigned threads) {
  ui_wait_reason = reason;
  ui_wait_threads = threads;
  return 0;
}

static int kernel_pointer(uintptr_t value) {
  return (value >> 48) == 0xffff && !(value & 7);
}

static int ui_threads_clear(pid_t pid, uintptr_t address,
                            const struct shellui_context *c, int worker_runs) {
  if (c->ui_active)
    return ui_wait("a UI callback is running", 0);

  struct shellui_feature features[SHELLUI_FEATURE_MAX] = {};

  if (read_features(pid, address, c, features))
    return ui_wait("feature records unreadable", 0);

  uintptr_t proc = kernel_get_proc(pid), td = 0;

  if (!proc || kernel_copyout(proc + 0x10, &td, sizeof(td)) ||
      !kernel_pointer(td))
    return ui_wait("no thread list at proc+0x10", 0);

  unsigned count = 0;
  int worker_seen = 0;

  for (; td && count < 1024; ++count) {
    uintptr_t owner = 0, next = 0;
    lwpid_t tid = 0;

    if (!kernel_pointer(td) || kernel_copyout(td + 8, &owner, sizeof(owner)) ||
        owner != proc || kernel_copyout(td + 0x88, &tid, sizeof(tid)) ||
        tid <= 0 || kernel_copyout(td + 0x10, &next, sizeof(next)) ||
        next == td)
      return ui_wait("thread list does not have the expected layout", count);

    td = next;

    if (tid == c->worker_tid) {
      worker_seen = 1;
      continue;
    }

    struct reg r;

    if (pt_getregs(tid, &r))
      return ui_wait("a listed thread refused PT_GETREGS", count);

    if ((r.r_rip >= c->image && r.r_rip < c->image + c->image_size) ||
        (r.r_rip >= c->ui_target && r.r_rip < c->ui_target + 32) ||
        (c->ui_trampoline && r.r_rip >= c->ui_trampoline &&
         r.r_rip < c->ui_trampoline + PAGE_SIZE))
      return ui_wait("a thread is inside the frame hook", count);

    for (unsigned i = 0; i < c->feature_count; ++i) {
      const struct shellui_feature *f = &features[i];
      uintptr_t target = f->code.patch.original.address;
      uintptr_t trampoline = f->kind == 1 ? f->code.hook.trampoline : 0;

      if ((r.r_rip >= target && r.r_rip < target + MAX_HOOK_LENGTH) ||
          (trampoline && r.r_rip >= trampoline &&
           r.r_rip < trampoline + PAGE_SIZE))
        return ui_wait("a thread is inside a hooked method", count);
    }
  }

  if (td || !count)
    return ui_wait("thread list did not end", count);

  if (worker_runs && !worker_seen)
    return ui_wait("worker thread is not in the list", count);

  return 1;
}

static struct detour_hook ui_detour(const struct shellui_context *c) {
  struct detour_hook hook = {
      .original = {.address = c->ui_target, .hook_len = c->ui_patch_size},
      .destination = c->ui_callback,
      .trampoline = c->ui_trampoline,
      .installed = c->ui_installed};

  memcpy(hook.original.original_bytes, c->ui_original, sizeof(c->ui_original));
  return hook;
}

static int install_ui_hook(pid_t pid, uintptr_t address,
                           struct shellui_context *c) {
  if (!c->ui_target || !c->ui_callback) {
    LOG_PUTS("[Mono] The worker found no UI frame hook target; ShellUI stays "
             "stock");
    errno = ENOENT;
    return -1;
  }

  int declined = 0;

  for (int attempt = 0; attempt < 30; ++attempt) {
    if (attach_shell(pid)) {
      LOG_PRINTF("[Mono] Could not stop SceShellUI for the UI hook: errno=%d\n",
                 errno);
      return -1;
    }

    LogHold hold;

    if (pt_copyout(pid, address, c, sizeof(*c))) {
      detach_shell(pid);
      LOG_PUTS("[Mono] Could not read the worker context");
      return -1;
    }

    if (!ui_threads_clear(pid, address, c, 1)) {
      detach_shell(pid);

      if (attempt == 0 || attempt == 29)
        LOG_PRINTF("[Mono] UI hook attempt %d is waiting: %s (%u threads "
                   "checked)\n",
                   attempt, ui_wait_reason, ui_wait_threads);

      usleep(10000);
      continue;
    }

    struct detour_hook hook = ui_detour(c);
    int error = detour_function(pid, &hook) ? 0 : -1;

    if (!error) {
      c->ui_patch_size = hook.original.hook_len;
      c->ui_trampoline = hook.trampoline;
      memcpy(c->ui_original, hook.original.original_bytes, c->ui_patch_size);
      c->ui_installed = 1;
      error = pt_copyin(pid, c, address, sizeof(*c));

      if (!error)
        error = install_features(pid, address, c);

      if (!error)
        error = commit_detour(pid, &hook);
    }

    if (error) {
      if (hook.installed || restore_features(pid, address, c)) {
        LOG_PUTS("[Mono] Hook write/restore failed; retaining callback memory");
        detach_shell(pid);
        return -1;
      }

      c->ui_installed = 0;

      uint32_t disabled = 0;

      pt_copyin(pid, &disabled,
                address + offsetof(struct shellui_context, ui_installed), 4);
      release_detour(pid, &hook);
      release_features(pid, address, c);
      c->ui_trampoline = hook.trampoline;
      pt_copyin(pid, &c->ui_trampoline,
                address + offsetof(struct shellui_context, ui_trampoline), 8);
    }

    if (detach_shell(pid)) {
      hen_log(ERROR,
              "[Mono] Could not resume SceShellUI (pid %d) after the UI hook: "
              "errno=%d",
              (int)pid, errno);
      return -1;
    }

    if (error && ++declined < 3) {
      LOG_PRINTF("[Mono] UI frame hook attempt %d failed; retrying\n",
                 declined);
      usleep(100000);
      continue;
    }

    if (error)
      LOG_PRINTF("[Mono] UI frame hook declined at %#lx\n",
                 (unsigned long)c->ui_target);
    else
      LOG_PRINTF("[Mono] Installed %u debug/toolbox hooks and patches\n",
                 c->feature_count);

    return error;
  }

  LOG_PRINTF("[Mono] UI frame hook busy (%s, %u threads checked); left "
             "unchanged\n",
             ui_wait_reason, ui_wait_threads);

  return -1;
}

static void log_modules(pid_t pid) {
  unsigned shown = 0;

  for (const ModuleInfo &module : list_proc_modules(pid)) {
    if (shown == 80)
      break;

    LOG_PRINTF("[Inject] Module 0x%x %s\n", module.handle, module.name);
    ++shown;
  }

  LOG_PRINTF("[Inject] %u modules listed\n", shown);
}

static const char *const worker_modules[] = {"libmonosgen-2.0.sprx",
                                             "libMonoVirtualMachine.sprx",
                                             "libMonoVirtualMachineBridge.sprx",
                                             "libSceLibcInternal.sprx",
                                             "libkernel_sys.sprx",
                                             "libSceSystemService.sprx",
                                             "libkernel.sprx",
                                             "libkernel_web.sprx"};

static void log_unresolved(const char *symbol, unsigned searched) {
  LOG_PRINTF("[Mono] Unresolved ShellUI import: %s (searched %u modules)\n",
             symbol, searched);
}

static intptr_t load_worker(pid_t pid, uint8_t *elf, size_t size,
                            intptr_t *base, size_t *mapped) {
  ElfMap map;

  map.modules = worker_modules;
  map.module_count = sizeof(worker_modules) / sizeof(*worker_modules);
  map.unresolved = log_unresolved;

  intptr_t entry = map_elf(pid, elf, size, map);

  switch (map.error) {
  case ElfError::None:
    *base = map.base;
    *mapped = map.size;
    return entry;
  case ElfError::Crt:
    LOG_PUTS("[Inject] ShellUI must not require CRT constructors, "
             "destructors, or TLS");
    break;
  case ElfError::Load:
    LOG_PT_PERROR(pid, "elfldr_load");
    break;
  case ElfError::Unresolved:
    LOG_PRINTF("[Mono] %u of %u ShellUI imports are unresolved; not starting "
               "the worker\n",
               map.unresolved_count, map.imports);
    log_modules(pid);
    break;
  default:
    hen_log(ERROR, "[Inject] ShellUI image mapping failed in pid %d: code %d",
            (int)pid, (int)map.error);
    break;
  }

  return 0;
}

int worker_start(pid_t pid, uint8_t *elf, size_t elf_size) {
  if (pid <= 0 || !elf_valid(elf, elf_size) ||
      ((Elf64_Ehdr *)elf)->e_type != ET_DYN) {
    errno = ENOEXEC;
    return -1;
  }

  unsigned handle = 0;
  dynlib_obj_t module;
  struct shellui_context context = {.magic = SHELLUI_CONTEXT_MAGIC};

  context.ui_options = worker_options;
  context.fan_target = worker_fan[0];
  context.fan_stock = worker_fan[1];
  memcpy((void *)context.numbers, worker_numbers, sizeof(worker_numbers));
  memcpy((void *)context.overlay_colors, worker_colors, sizeof(worker_colors));

  if (kernel_dynlib_handle(pid, "libkernel_sys.sprx", &handle) ||
      kernel_dynlib_obj(pid, handle, &module)) {
    hen_log(ERROR,
            "[Inject] libkernel_sys.sprx not found in SceShellUI (pid %d)",
            (int)pid);
    return -1;
  }

#define RESOLVE(field, symbol)                                                 \
  do {                                                                         \
    context.field =                                                            \
        (__typeof__(context.field))kernel_dynlib_dlsym(pid, handle, symbol);   \
    if (!context.field) {                                                      \
      LOG_PUTS("[Inject] Missing " symbol);                                    \
      return -1;                                                               \
    }                                                                          \
  } while (0)

  RESOLVE(attr_init, "scePthreadAttrInit");
  RESOLVE(notify_fn, "sceKernelSendNotificationRequest");
  RESOLVE(attr_stack, "scePthreadAttrSetstacksize");
  RESOLVE(attr_destroy, "scePthreadAttrDestroy");
  RESOLVE(pthread_create, "scePthreadCreate");
  RESOLVE(pthread_self_fn, "scePthreadSelf");
  RESOLVE(pthread_detach_fn, "scePthreadDetach");
  RESOLVE(attr_detach, "scePthreadAttrSetdetachstate");
  RESOLVE(recvfrom_fn, "recvfrom");
  RESOLVE(sendto_fn, "sendto");
  RESOLVE(socket_fn, "socket");
  RESOLVE(bind_fn, "bind");
  RESOLVE(connect_fn, "connect");
  RESOLVE(close_fn, "close");
  RESOLVE(open_fn, "open");
  RESOLVE(read_fn, "read");
  RESOLVE(send_fn, "send");
  RESOLVE(kill_fn, "kill");
  RESOLVE(setsockopt_fn, "setsockopt");
  RESOLVE(usleep_fn, "usleep");

  context.sandbox_word = (__typeof__(context.sandbox_word))kernel_dynlib_dlsym(
      pid, handle, "sceKernelGetFsSandboxRandomWord");
  context.cpu_temperature =
      (__typeof__(context.cpu_temperature))kernel_dynlib_dlsym(
          pid, handle, "sceKernelGetCpuTemperature");
  context.soc_temperature =
      (__typeof__(context.soc_temperature))kernel_dynlib_dlsym(
          pid, handle, "sceKernelGetSocSensorTemperature");
  context.getsockname_fn =
      (__typeof__(context.getsockname_fn))kernel_dynlib_dlsym(pid, handle,
                                                              "getsockname");
#undef RESOLVE

  unsigned net_handle = 0;

  if (!kernel_dynlib_handle(pid, "libSceNetCtl.sprx", &net_handle))
    context.net_info = (__typeof__(context.net_info))kernel_dynlib_dlsym(
        pid, net_handle, "sceNetCtlGetInfo");

  if (attach_shell(pid)) {
    hen_log(ERROR,
            "[Inject] Could not stop SceShellUI (pid %d) for the libkernel "
            "scan: errno=%d",
            (int)pid, errno);
    return -1;
  }

  uint8_t bytes[4096];

  for (size_t off = 0; off < module.textsize && !context.thr_self_fn;
       off += sizeof(bytes) - 16) {
    size_t length = module.textsize - off;

    if (length > sizeof(bytes))
      length = sizeof(bytes);

    if (pt_copyout(pid, module.mapbase + off, bytes, length)) {
      detach_shell(pid);
      hen_log(ERROR,
              "[Inject] Could not read libkernel text at %#llx (%zu bytes, "
              "offset %zu of %llu)",
              (unsigned long long)(module.mapbase + off), length, off,
              (unsigned long long)module.textsize);
      return -1;
    }

    for (size_t j = 0; j + 12 <= length; ++j) {
      uint8_t self_prefix[] = {0x48, 0xc7, 0xc0, 0,    0,    0,
                               0,    0x49, 0x89, 0xca, 0x0f, 0x05};
      uint32_t self_number = SYS_thr_self;

      memcpy(self_prefix + 3, &self_number, sizeof(self_number));

      if (!memcmp(bytes + j, self_prefix, sizeof(self_prefix)))
        context.thr_self_fn = (int (*)(long *))(module.mapbase + off + j);
    }
  }

  if (detach_shell(pid)) {
    hen_log(ERROR,
            "[Inject] Could not resume SceShellUI (pid %d) after the libkernel "
            "scan: errno=%d",
            (int)pid, errno);
    return -1;
  }

  if (!context.thr_self_fn) {
    LOG_PUTS("[Inject] Missing libkernel thr_self stub");
    return -1;
  }

  if (attach_shell(pid)) {
    hen_log(ERROR,
            "[Inject] Could not stop SceShellUI (pid %d) to map the worker: "
            "errno=%d",
            (int)pid, errno);
    return -1;
  }

  hen_log_hold();

  intptr_t image = 0, memory = -1;
  size_t image_size = 0;
  const size_t stack_size = 128 * 1024;
  int error = -1, submitted = 0;

  intptr_t create_result = -1;
  uint64_t args[6];
  const char thread_name[] = "nexHEN Bootstrap";
  intptr_t entry = load_worker(pid, elf, elf_size, &image, &image_size);

  if (!entry)
    goto done;

  hen_log(DEBUG,
          "[Inject] Worker image mapped at %#llx (%zu bytes), entry %#llx",
          (unsigned long long)image, image_size, (unsigned long long)entry);
  memory = pt_mmap(pid, 0, PAGE_SIZE + stack_size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

  if (memory == -1) {
    hen_log(ERROR,
            "[Inject] Could not allocate the bootstrap context (%zu bytes) in "
            "pid %d: errno=%d",
            PAGE_SIZE + stack_size, (int)pid, errno);
    goto done;
  }

  context.image = image;
  context.image_size = image_size;
  context.context_size = PAGE_SIZE + stack_size;

  if (pt_copyin(pid, &context, memory, sizeof(context))) {
    hen_log(ERROR,
            "[Inject] Could not write the bootstrap context at %#llx in pid "
            "%d: errno=%d",
            (unsigned long long)memory, (int)pid, errno);
    goto done;
  }

  if (pt_copyin(pid, thread_name, memory + 0x900, sizeof(thread_name)))
    goto done;

  args[0] = memory + 0x808;
  args[1] = 0;
  args[2] = entry;
  args[3] = memory;
  args[4] = memory + 0x900;
  args[5] = 0;
  submitted = 1;

  if (pt_call(pid, (intptr_t)context.pthread_create, args, &create_result)) {
    LOG_PT_PERROR(pid, "bootstrap pthread call; retaining uncertain mappings");
    goto done;
  }

  if (create_result) {
    submitted = 0;
    LOG_PRINTF("[Inject] Bootstrap pthread creation failed: %#lx\n",
               (unsigned long)create_result);
    goto done;
  }

  error = 0;

done:
  if (!submitted) {
    if (memory != -1)
      pt_munmap(pid, memory, PAGE_SIZE + stack_size);

    if (image)
      pt_munmap(pid, image, image_size);
  }

  if (detach_shell(pid)) {
    LOG_PT_PERROR(pid, "detach managed bootstrap");
    error = -1;
  }

  hen_log_release();

  if (error)
    LOG_PRINTF("[Inject] Bootstrap pthread creation failed; result=%d\n",
               error);

  if (!error) {
    log_pid = pid;
    log_context = memory;

    for (int i = 0; i < 50; ++i) {
      drain_logs();

      int unreadable = read_shell(pid, memory, &context, sizeof(context));

      if (!unreadable && context.ready == 3) {
        drain_logs();

        if (install_ui_hook(pid, memory, &context))
          return -1;

        LOG_PRINTF(
            "[Inject] ShellUI worker acknowledged startup; notification=%#x\n",
            context.notification_result);

        return 0;
      }

      usleep(100000);
    }

    LOG_PRINTF(
        "[Inject] Worker not ready: stage=%u create_result=%#x; no retry\n",
        context.ready, context.create_result);
    errno = ETIMEDOUT;

    return -1;
  }

  return error;
}

static int thread_gone(long result, int error) {
  return result == -1 && (error == ESRCH || error == EPIPE);
}

int worker_stop(pid_t pid, uintptr_t address) {
  struct shellui_context context;
  long bootstrap_tid = 0;

  if (!address || read_shell(pid, address, &context, sizeof(context)) ||
      context.magic != SHELLUI_CONTEXT_MAGIC || !context.image ||
      !context.image_size || context.image_size > 32 * 1024 * 1024 ||
      context.context_size != PAGE_SIZE + 128 * 1024 ||
      context.worker_tid <= 0 ||
      read_shell(pid, address + 0x800, &bootstrap_tid, sizeof(bootstrap_tid)) ||
      bootstrap_tid <= 0) {
    hen_log(ERROR,
            "[Unload] Worker context at %#llx in pid %d is unreadable or not "
            "valid; nothing was unloaded",
            (unsigned long long)address, (int)pid);
    errno = EINVAL;
    return -1;
  }

  long worker = 0, bootstrap = 0;
  int worker_error = 0, bootstrap_error = 0;

  for (int i = 0; i < 30; ++i) {
    usleep(100000);

    if (attach_shell(pid)) {
      hen_log(ERROR,
              "[Unload] Could not stop SceShellUI (pid %d) on pass %d: "
              "errno=%d",
              (int)pid, i, errno);
      return -1;
    }

    LogHold hold;
    int error = -1;

    if (pt_copyout(pid, address, &context, sizeof(context))) {
      detach_shell(pid);
      return -1;
    }

    if (context.ui_installed) {
      if (!context.ui_clean || !ui_threads_clear(pid, address, &context, 0)) {
        detach_shell(pid);
        continue;
      }

      struct detour_hook hook = ui_detour(&context);

      if (restore_features(pid, address, &context)) {
        hen_log(ERROR,
                "[Unload] Could not restore the %u hooks and patches: errno=%d",
                context.feature_count, errno);
        detach_shell(pid);
        return -1;
      }

      if (restore_detour(pid, &hook)) {
        detach_shell(pid);
        errno = EBUSY;
        return -1;
      }

      context.ui_installed = 0;

      uint32_t disabled = 0;

      if (pt_copyin(pid, &disabled,
                    address + offsetof(struct shellui_context, ui_installed),
                    4)) {
        detach_shell(pid);
        return -1;
      }

      LOG_PUTS("[Mono] UI frame hook restored after widget cleanup");
    }

    errno = 0;
    worker = pt_syscall(pid, SYS_thr_kill, (uint64_t)context.worker_tid, 0ULL,
                        0ULL, 0ULL, 0ULL, 0ULL);
    worker_error = errno;

    int worker_gone = thread_gone(worker, worker_error);

    errno = 0;
    bootstrap = pt_syscall(pid, SYS_thr_kill, (uint64_t)bootstrap_tid, 0ULL,
                           0ULL, 0ULL, 0ULL, 0ULL);
    bootstrap_error = errno;

    int bootstrap_gone = thread_gone(bootstrap, bootstrap_error);

    if (worker_gone && bootstrap_gone) {
      error = release_features(pid, address, &context);

      if (!error)
        error = context.ui_trampoline
                    ? pt_munmap(pid, context.ui_trampoline, PAGE_SIZE)
                    : 0;

      if (!error)
        error = pt_munmap(pid, context.image, context.image_size);

      if (!error)
        error = pt_munmap(pid, address, context.context_size);

      int detached = detach_shell(pid);

      if (error || detached)
        hen_log(ERROR,
                "[Unload] Worker threads ended but memory release failed: "
                "release=%d detach=%d image=%#llx size=%zu",
                error, detached, (unsigned long long)context.image,
                context.image_size);

      return error || detached ? -1 : 0;
    }

    if (detach_shell(pid))
      return -1;
  }

  LOG_PRINTF("[Unload] Timed out: ready=%u worker tid=%ld result=%ld errno=%d "
             "bootstrap tid=%ld result=%ld errno=%d\n",
             context.ready, context.worker_tid, worker, worker_error,
             bootstrap_tid, bootstrap, bootstrap_error);
  errno = ETIMEDOUT;

  return -1;
}
