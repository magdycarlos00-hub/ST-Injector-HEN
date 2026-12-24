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

#include "globals.h"
#include "log.h"
#include "payload.h"
#include "process.h"
#include "system.h"
#include "system_includes.h"

#ifdef __PROSPERO__
extern "C" {
#include "elfldr.h"

#include <sys/event.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
}
#endif

#ifdef __ORBIS__

pid_t spawn_payload(const char *name, const uint8_t *data, size_t size) {
  if (!relay_elf(data, size))
    return -1;

  for (int i = 0; i < 100; ++i) {
    pid_t pid = find_proc_by_name(name);

    if (pid > 0)
      return pid;

    usleep(100000);
  }

  hen_log(WARN, "[Relay] Forwarded %s, but its process did not appear", name);

  errno = ETIMEDOUT;

  return -1;
}

bool is_legacy_elf(const uint8_t *data, size_t size) {
  Elf64_Ehdr header;

  if (!is_elf_header(data, size) || size < sizeof(header))
    return false;

  memcpy(&header, data, sizeof(header));

  if (header.e_ident[EI_CLASS] != ELFCLASS64 ||
      header.e_phentsize != sizeof(Elf64_Phdr) || !header.e_phnum ||
      header.e_phoff > size ||
      (size - header.e_phoff) / sizeof(Elf64_Phdr) < header.e_phnum)
    return false;

  for (unsigned i = 0; i < header.e_phnum; ++i) {
    Elf64_Phdr segment;

    memcpy(&segment, data + header.e_phoff + i * sizeof(segment),
           sizeof(segment));

    if (segment.p_type != PT_DYNAMIC)
      continue;

    if (segment.p_offset > size || size - segment.p_offset < segment.p_filesz)
      return false;

    for (uint64_t at = 0; at + sizeof(Elf64_Dyn) <= segment.p_filesz;
         at += sizeof(Elf64_Dyn)) {
      Elf64_Dyn entry;

      memcpy(&entry, data + segment.p_offset + at, sizeof(entry));

      if (entry.d_tag == DT_NULL)
        break;

      if (entry.d_tag == DT_NEEDED)
        return false;
    }
  }

  return true;
}

bool relay_bin(const uint8_t *data, size_t size) {
  int fd = connect_local(NEXHEN_PAYLOAD_PORT, 15);

  if (fd < 0) {
    hen_log(FAIL, "[Relay] binldr is not accepting connections on port %d: %s",
            NEXHEN_PAYLOAD_PORT, strerror(errno));
    return false;
  }

  const std::string header =
      "POST /payload HTTP/1.1\r\nHost: localhost\r\nContent-Length: " +
      std::to_string(size) + "\r\n\r\n";
  bool ok =
      send_all(fd, header.data(), header.size()) && send_all(fd, data, size);
  std::string response;
  char block[256];

  while (ok && response.size() < 4096) {
    ssize_t count = recv(fd, block, sizeof(block), 0);

    if (count < 0 && errno == EINTR)
      continue;

    if (count <= 0)
      break;

    response.append(block, count);
  }

  close(fd);

  if (!ok || !response.starts_with("HTTP/1.1 202 ")) {
    hen_log(FAIL, "[Relay] binldr did not start the BIN payload: %s",
            response.empty() ? "no answer" : response.c_str());
    return false;
  }

  return true;
}

static bool wait_for_loader(pid_t previous_pid, bool restart) {
  pid_t current_pid = -1;
  bool previous_running = false;

  for (int i = 0; i < 150; ++i) {
    current_pid = find_proc_by_name("elfldr.elf");
    previous_running =
        previous_pid > 0 && !(kill(previous_pid, 0) && errno == ESRCH);

    if (current_pid <= 0 || (restart && current_pid == previous_pid) ||
        (restart && previous_running)) {
      usleep(100000);
      continue;
    }

    int fd = connect_local(ELFLDR_PORT, 10);

    if (fd >= 0) {
      close(fd);
      hen_log(PASS, "[Boot] elfldr listening on 9021");
      return true;
    }

    usleep(100000);
  }

  hen_log(
      FAIL,
      "[Boot] elfldr did not open port 9021: the previous loader pid %d %s, "
      "the elfldr.elf process is pid %d",
      (int)previous_pid, previous_running ? "is still running" : "is gone",
      (int)current_pid);

  return false;
}

void *map_executable(size_t size) {
  register long r10 __asm__("r10") = MAP_PRIVATE | MAP_ANONYMOUS;
  register long r8 __asm__("r8") = -1;
  register long r9 __asm__("r9") = 0;
  unsigned long result;
  char failed;

  __asm__ __volatile__(
      "syscall"
      : "=a"(result), "=@ccc"(failed), "+r"(r10), "+r"(r8), "+r"(r9)
      : "a"(477L), "D"(0L), "S"(size), "d"(PROT_READ | PROT_WRITE | PROT_EXEC)
      : "rcx", "r11", "memory");

  if (failed) {
    errno = (int)result;

    return MAP_FAILED;
  }

  return (void *)result;
}

static pid_t other_daemon(pid_t parent) {
  for (const process_info &process : proc_list())
    if (process.process_id != parent && process.process_id != getpid() &&
        (process.name == NAME " Daemon" || process.thread_name == NAME
                                               " Daemon"))
      return process.process_id;

  return -1;
}

static pid_t fork_daemon_restarter(const std::vector<uint8_t> &daemon) {
  const pid_t parent = getpid();
  const pid_t child = fork();

  if (child != 0)
    return child;

  for (int fd = 3; fd < 1024; ++fd)
    close(fd);

  sceKernelSetProcessName(NAME " Restarter");
  setsid();
  signal(SIGHUP, SIG_IGN);
  signal(SIGTERM, SIG_IGN);
  signal(SIGCHLD, SIG_DFL);

  bool listening = false;

  for (int i = 0; i < 300; ++i) {
    usleep(100000);

    if (!listening && port_open(ELFLDR_PORT))
      listening = true;

    const bool gone = kill(parent, 0) && errno == ESRCH;
    const bool became_loader =
        !gone && listening && find_proc_by_name("elfldr.elf") == parent;

    if (!gone && !became_loader && i >= 150)
      break;

    if (!(gone || became_loader) || !listening)
      continue;

    pid_t other = other_daemon(parent);

    if (other <= 0) {
      usleep(1500000);
      other = other_daemon(parent);
    }

    if (other > 0) {
      hen_log(INFO, "[Boot] Restarter: daemon pid %d is already running",
              (int)other);
      break;
    }

    hen_log(INFO,
            "[Boot] Restarter: the loader replaced pid %d; starting "
            "the daemon again",
            (int)parent);
    relay_elf(daemon.data(), daemon.size());
    break;
  }

  _exit(0);
}

static bool start_loader(pid_t previous_pid, bool respawn_daemon) {
  std::vector<uint8_t> bin;

  if (!read_payload(ASSETS_DIR "elfldr.bin", bin)) {
    LOG_PERROR("read bundled elfldr.bin");
    return false;
  }

  size_t size = (bin.size() + 0x3fff) & ~size_t(0x3fff);
  void *mapping = map_executable(size);

  if (mapping == MAP_FAILED) {
    LOG_PERROR("map elfldr.bin");
    return false;
  }

  memcpy(mapping, bin.data(), bin.size());

  struct sigaction previous {};

  if (sigaction(SIGCHLD, nullptr, &previous)) {
    munmap(mapping, size);
    return false;
  }

  std::vector<uint8_t> daemon;
  pid_t restarter = -1;

  if (respawn_daemon && read_payload(ASSETS_DIR "daemon.elf", daemon))
    restarter = fork_daemon_restarter(daemon);

  int result = reinterpret_cast<int (*)(void)>(mapping)();

  if (restarter > 0) {
    kill(restarter, SIGKILL);

    for (int i = 0; i < 200; ++i)
      if (waitpid(restarter, nullptr, WNOHANG) != 0 ||
          (kill(restarter, 0) && errno == ESRCH))
        break;
      else
        usleep(10000);
  }

  int restored = sigaction(SIGCHLD, &previous, nullptr);
  pid_t spawned = find_proc_by_name("elfldr.elf");
  bool listening = port_open(ELFLDR_PORT);

  munmap(mapping, size);
  if (result || restored) {
    hen_log(ERROR,
            "[Boot] Bundled elfldr returned %d; loader pid %d, port 9021 %s; "
            "SIGCHLD restore=%d",
            result, (int)spawned, listening ? "open" : "closed", restored);
    return false;
  }

  return true;
}

bool start_elfldr(bool restart, bool respawn_daemon) {
  pid_t previous_pid = find_proc_by_name("elfldr.elf");
  int fd = connect_local(ELFLDR_PORT, 10);

  if (fd >= 0 && !restart) {
    close(fd);
    return true;
  }

  if (fd >= 0) {
    close(fd);

    std::vector<uint8_t> elf;

    if (read_payload(ASSETS_DIR "elfldr.elf", elf) &&
        relay_elf(elf.data(), elf.size())) {
      if (wait_for_loader(previous_pid, true))
        return true;
    }

    if (port_open(ELFLDR_PORT)) {
      hen_log(INFO, "[Boot] The running loader was not replaced; keeping it");
      return true;
    }

    hen_log(WARN,
            "[Boot] No loader is listening after the replacement; starting "
            "the bundled one");
  }

  return start_loader(previous_pid, respawn_daemon) &&
         wait_for_loader(previous_pid, restart);
}

bool revive_daemon() {
  static std::mutex mutex;
  static pid_t owned_pid = -1;
  std::lock_guard<std::mutex> guard(mutex);

  if (owned_pid > 0) {
    int status;
    pid_t result = waitpid(owned_pid, &status, WNOHANG);

    if (result == owned_pid || (result < 0 && errno == ECHILD))
      owned_pid = -1;
  }

  pid_t pid = find_proc_by_name(NAME " Daemon");

  if (pid > 0) {
    hen_log(WARN,
            "[IPC] Not reviving the daemon: pid %d is running but its port "
            "is closed",
            (int)pid);
    return false;
  }

  std::vector<uint8_t> elf;

  if (!read_payload(ASSETS_DIR "daemon.elf", elf)) {
    hen_log(ERROR, "[IPC] Cannot revive the daemon: " ASSETS_DIR
                   "daemon.elf is unreadable");
    return false;
  }

  pid = spawn_payload(NAME " Daemon", elf.data(), elf.size());

  if (pid <= 0)
    return false;

  owned_pid = pid;
  hen_log(INFO, "[IPC] Revived the daemon");

  return true;
}

#endif

#ifdef __PROSPERO__

static int __attribute__((force_align_arg_pointer)) spawn_entry(void *argv) {
  if (__syscall(0x23b, 0L))
    return -1;

  if (open("/dev/deci_stdin", O_RDONLY) < 0 ||
      open("/dev/deci_stdout", O_WRONLY) < 0 ||
      open("/dev/deci_stderr", O_WRONLY) < 0)
    return -1;

  if (ptrace(PT_TRACE_ME, 0, 0, 0))
    return -1;

  execve("/system/vsh/app/NPXS40112/eboot.bin", (char *const *)argv, 0);

  return -1;
}

static pid_t abandon(pid_t pid, void *stack, int queue, bool created) {
  if (created) {
    pt_detach(pid, SIGKILL);
  }

  if (stack)
    munmap(stack, PAGE_SIZE);

  if (queue >= 0)
    close(queue);

  return -1;
}

pid_t spawn_payload(char *argv[], uint8_t *start, size_t size) {
  if (elfldr_sanity_check(start, size)) {
    hen_log(FAIL, "[Payload] Spawn refused: %zu bytes are not a loadable ELF",
            size);
    errno = ENOEXEC;
    return -1;
  }

  const int queue = kqueue();

  if (queue < 0)
    return -1;

  void *stack = mmap(nullptr, PAGE_SIZE, PROT_READ | PROT_WRITE,
                     MAP_ANON | MAP_PRIVATE, -1, 0);

  if (stack == MAP_FAILED)
    return abandon(-1, nullptr, queue, false);

  const pid_t pid =
      rfork_thread(RFPROC | RFCFDG | RFMEM, (char *)stack + PAGE_SIZE - 8,
                   spawn_entry, argv);

  if (pid < 0) {
    hen_log(ERROR, "[Payload] Spawn: rfork failed: errno=%d (%s)", errno,
            strerror(errno));
    return abandon(-1, stack, queue, false);
  }

  struct kevent event;

  EV_SET(&event, pid, EVFILT_PROC, EV_ADD, NOTE_EXEC, 0, 0);

  if (kevent(queue, &event, 1, &event, 1, 0) < 0 || waitpid(pid, 0, 0) < 0) {
    hen_log(ERROR, "[Payload] Spawn: pid %d never reached exec: errno=%d (%s)",
            (int)pid, errno, strerror(errno));
    kill(pid, SIGKILL);

    while (waitpid(pid, 0, 0) < 0 && errno == EINTR) {
    }

    return abandon(-1, stack, queue, false);
  }

  munmap(stack, PAGE_SIZE);
  close(queue);

  const intptr_t libkernel_entry = kernel_dynlib_entry_addr(pid, 1);
  const intptr_t main_entry = kernel_dynlib_entry_addr(pid, 0);

  if (!libkernel_entry || !main_entry) {
    hen_log(ERROR,
            "[Payload] Spawn: pid %d has no entry addresses (libkernel 0x%llx, "
            "main 0x%llx)",
            (int)pid, (unsigned long long)libkernel_entry,
            (unsigned long long)main_entry);
    return abandon(pid, nullptr, -1, true);
  }

  const bool modern = kernel_get_fw_version() >= 0x14000000;

  if (pt_breakat(pid, libkernel_entry + 15)) {
    hen_log(ERROR,
            "[Payload] Spawn: pid %d did not stop at the libkernel entry "
            "0x%llx",
            (int)pid, (unsigned long long)libkernel_entry);
    return abandon(pid, nullptr, -1, true);
  }

  elfldr_set_heap_size(pid, -1);

  if (pt_breakat(pid, main_entry + (modern ? 63 : 58))) {
    hen_log(ERROR,
            "[Payload] Spawn: pid %d did not stop at the main entry 0x%llx+%d "
            "(firmware 0x%08x)",
            (int)pid, (unsigned long long)main_entry, modern ? 63 : 58,
            (unsigned)kernel_get_fw_version());
    return abandon(pid, nullptr, -1, true);
  }

  elfldr_set_procname(pid, argv && argv[0] ? argv[0] : "payload.elf");

  if (elfldr_set_environ(pid, nullptr)) {
    hen_log(ERROR, "[Payload] Spawn: could not set the environment of pid %d",
            (int)pid);
    return abandon(pid, nullptr, -1, true);
  }

  if (elfldr_exec(pid, STDOUT_FILENO, start)) {
    hen_log(ERROR, "[Payload] Spawn: loading the ELF into pid %d failed",
            (int)pid);
    kill(pid, SIGKILL);
    return -1;
  }

  return pid;
}

pid_t spawn_payload(const char *name, uint8_t *start, size_t size) {
  char *argv[] = {(char *)name, nullptr};
  pid_t pid = spawn_payload(argv, start, size);

  if (pid < 0)
    hen_log(FAIL, "[Payload] Could not spawn %s: errno=%d (%s)", name, errno,
            strerror(errno));

  return pid;
}

static bool send_payload(const std::string &elf_path) {
  std::vector<uint8_t> payload;

  return read_payload(elf_path.c_str(), payload) &&
         relay_elf(payload.data(), payload.size());
}

bool run_payload(const char *name, int port, const char *path,
                 uint8_t *fallback, size_t fallback_size) {
  bool elfldr_up = port_open(ELFLDR_PORT) ||
                   (port > 0 && port != ELFLDR_PORT && port_open(port));

  if (elfldr_up && send_payload(path))
    return true;

  std::vector<uint8_t> file;

  if (read_payload(path, file) && is_elf_header(file.data(), file.size())) {
    hen_log(INFO, "[Payload] Loader %s; spawning %s directly from %s",
            elfldr_up ? "did not take it" : "is not listening", name, path);
    return spawn_payload(name, file.data(), file.size()) >= 0;
  }

  if (!fallback || !is_elf_header(fallback, fallback_size))
    return false;

  hen_log(WARN, "[Payload] %s is missing or not an ELF; using the built-in %s",
          path, name);

  return spawn_payload(name, fallback, fallback_size) >= 0;
}

bool revive_daemon() {
  hen_log(INFO, "[IPC] The daemon is unresponsive, reviving it");

  const pid_t old_daemon = find_proc_by_name(NAME " Daemon");

  if (old_daemon > 0 && !kill(old_daemon, SIGSTOP))
    wait_for(1000, 5, [&] { return is_stopped(old_daemon); });

  if (!kill_process(NAME " Daemon")) {
    hen_log(FAIL, "[IPC] The old daemon will not die, not restarting it");
    return false;
  }

  if (!send_payload(ASSETS_DIR "daemon.elf")) {
    hen_log(ERROR, "[IPC] Could not restart the daemon");
    return false;
  }

  for (int i = 0; i < IPC_REVIVE_WAIT; i++) {
    if (port_open(LOCAL_PORT)) {
      hen_log(PASS, "[IPC] The daemon came back after %d second(s)", i + 1);
      return true;
    }

    sleep(1);
  }

  hen_log(FAIL, "[IPC] The daemon did not come back");

  return false;
}

#endif
