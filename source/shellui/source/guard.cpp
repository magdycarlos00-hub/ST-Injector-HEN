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

#ifdef __ORBIS__

#include "config.h"
#include "ipc.h"
#include "log.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

#include "core.h"
#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "helpers.h"
#include "nav_patch.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "utilities.h"

#include <time.h>

static pid_t daemon_pid(void) {
  pid_t pid = -1;
  int fd = api->open_fn(SYS_TMP "daemon.pid", O_RDONLY);

  if (fd >= 0) {
    if (api->read_fn(fd, &pid, sizeof(pid)) != sizeof(pid))
      pid = -1;

    api->close_fn(fd);
  }

  return pid;
}

void notify_line(const char *text) {
  nexhen_notification request{};

  prepare_notification(&request, text);
  api->notify_fn(0, &request, sizeof(request), 0);
}

static bool first_load_since_boot() {
  const int fd =
      api->open_fn(WELCOME_MARKER, O_WRONLY | O_CREAT | O_EXCL, 0666);

  if (fd < 0)
    return false;

  api->close_fn(fd);

  return true;
}

static void notify_loaded(const char *message) {
  nexhen_notification request{};

  prepare_notification(&request, message);
  api->notification_result = api->notify_fn(0, &request, sizeof(request), 0);
  if (api->notification_result)
    hen_log(FAIL, "[ShellUI] Notification failed");
}

void *shellui_worker(void *argument) {
  auto *c = static_cast<shellui_context *>(argument);

  if (!c || c->magic != SHELLUI_CONTEXT_MAGIC)
    return 0;

  if (api->thr_self_fn(&c->worker_tid) || c->worker_tid <= 0)
    return 0;

  int guard = api->socket_fn(AF_INET, SOCK_DGRAM, 0);

  if (guard < 0)
    return 0;

  struct sockaddr_in address = {0};

  address.sin_family = AF_INET;
  address.sin_addr.s_addr = 0x0100007f;
  address.sin_port =
      (unsigned short)((SHELLUI_GUARD_PORT >> 8) | (SHELLUI_GUARD_PORT << 8));

  if (api->bind_fn(guard, (struct sockaddr *)&address, sizeof(address))) {
    api->close_fn(guard);
    return 0;
  }

  hen_log(INFO, "[ShellUI] %s build %s managed pthread initialized",
          version_name, build_number);

  bool welcome_pending = first_load_since_boot();

  install_mono_hooks();
  c->ready = 3;

  unsigned failures = 0;
  unsigned ticks = 0;
  time_t last_sample = 0;

  for (;;) {
    api->usleep_fn(50000);

    if (welcome_pending && home_finished()) {
      welcome_pending = false;
      notify_loaded(
          (std::string("Welcome to " NAME_SYM " ") + version_name).c_str());
    }

    save_settings();
    update_payloads();

    struct timespec now {};

    if (!clock_gettime(CLOCK_MONOTONIC, &now) && now.tv_sec != last_sample) {
      last_sample = now.tv_sec;
      sample_overlay(now.tv_sec);
    }

    for (unsigned handled = 0; handled < 16; ++handled) {
      struct sockaddr_in peer = {0};
      socklen_t peer_size = sizeof(peer);
      union {
        uint32_t command;
        shellui_logs_read_request logs_read;
        shellui_fps_request fps;
        shellui_set_request set;
      } packet = {0};

      ssize_t size =
          api->recvfrom_fn(guard, &packet, sizeof(packet), MSG_DONTWAIT,
                           (struct sockaddr *)&peer, &peer_size);

      if (size < (ssize_t)sizeof(uint32_t))
        break;

      if (peer.sin_addr.s_addr != 0x0100007f)
        continue;

      uint32_t command = packet.command;

      if (command == SHELLUI_LOGS_MAGIC) {
        shellui_logs_reply reply = {
            __atomic_load_n(&c->log_write, __ATOMIC_ACQUIRE) -
                __atomic_load_n(&c->log_read, __ATOMIC_ACQUIRE),
            __atomic_load_n(&c->game_app, __ATOMIC_ACQUIRE)};

        api->sendto_fn(guard, &reply, sizeof(reply), 0,
                       (struct sockaddr *)&peer, peer_size);
      } else if (command == SHELLUI_LOGS_READ_MAGIC &&
                 size == (ssize_t)sizeof(shellui_logs_read_request)) {
        shellui_logs_read_reply reply = {0};
        uint32_t end = __atomic_load_n(&c->log_write, __ATOMIC_ACQUIRE);
        uint32_t start = __atomic_load_n(&c->log_read, __ATOMIC_ACQUIRE);
        uint32_t available = end - start;
        uint32_t limit = packet.logs_read.limit < SHELLUI_LOG_CHUNK
                             ? packet.logs_read.limit
                             : SHELLUI_LOG_CHUNK;

        if (available > SHELLUI_LOG_SIZE) {
          __atomic_store_n(&c->log_read, end, __ATOMIC_RELEASE);
          available = 0;
        }

        if (available > limit)
          available = limit;

        const char *ring =
            reinterpret_cast<const char *>(c) + SHELLUI_LOG_OFFSET;
        uint32_t first = SHELLUI_LOG_SIZE - start % SHELLUI_LOG_SIZE;

        if (first > available)
          first = available;

        memcpy(reply.text, ring + start % SHELLUI_LOG_SIZE, first);
        memcpy(reply.text + first, ring, available - first);
        reply.length = available;

        if (api->sendto_fn(guard, &reply, sizeof(reply.length) + available, 0,
                           (struct sockaddr *)&peer, peer_size) >= 0 &&
            available)
          __atomic_store_n(&c->log_read, start + available, __ATOMIC_RELEASE);
      } else if (command == SHELLUI_FPS_MAGIC &&
                 size == (ssize_t)sizeof(shellui_fps_request)) {
        static uint32_t sequence;

        __atomic_store_n(&c->fps_sequence, (sequence += 2) | 1u,
                         __ATOMIC_RELEASE);
        c->fps_app = packet.fps.app;
        c->fps_centihz = packet.fps.centihz;
        c->fps_second = packet.fps.second;
        __atomic_store_n(&c->fps_sequence, sequence, __ATOMIC_RELEASE);
      } else if (command == SHELLUI_SET_MAGIC &&
                 size == (ssize_t)sizeof(shellui_set_request)) {
        const uint32_t *values = packet.set.values;

        if (packet.set.kind == SHELLUI_SET_OPTIONS) {
          __atomic_store_n(&c->ui_options,
                           (uint64_t)values[0] | (uint64_t)values[1] << 32,
                           __ATOMIC_RELEASE);
        } else if (packet.set.kind == SHELLUI_SET_COLORS) {
          for (unsigned i = 0; i < SHELLUI_COLOR_COUNT; ++i)
            __atomic_store_n(&c->overlay_colors[i], values[i],
                             __ATOMIC_RELEASE);
        } else if (packet.set.kind == SHELLUI_SET_FAN) {
          __atomic_store_n(&c->fan_target, values[0], __ATOMIC_RELEASE);
          __atomic_store_n(&c->fan_stock, values[1], __ATOMIC_RELEASE);
        } else if (packet.set.kind == SHELLUI_SET_NUMBERS) {
          for (unsigned i = 0; i < SHELLUI_NUMBER_COUNT; ++i)
            __atomic_store_n(&c->numbers[i], values[i], __ATOMIC_RELEASE);
        }
      } else if (command == SHELLUI_STOP_MAGIC ||
                 command == SHELLUI_STATUS_MAGIC) {
        uintptr_t context = (uintptr_t)c;

        if (command == SHELLUI_STOP_MAGIC && c->ui_installed) {
          __atomic_store_n(&c->ui_stop, 1, __ATOMIC_RELEASE);

          for (unsigned i = 0;
               i < 500 && !__atomic_load_n(&c->ui_clean, __ATOMIC_ACQUIRE); ++i)
            api->usleep_fn(10000);

          if (!c->ui_clean) {
            context = 0;
          }
        }

        api->sendto_fn(guard, &context, sizeof(context), 0,
                       (struct sockaddr *)&peer, peer_size);

        if (command == SHELLUI_STOP_MAGIC && context) {
          shutdown_mono();
          api->close_fn(guard);
          c->ready = 5;

          return 0;
        }
      }
    }

    if (++ticks < 40)
      continue;

    ticks = 0;

    int fd = connection(LOCAL_PORT);

    if (fd >= 0) {
      api->close_fn(fd);
      failures = 0;

      continue;
    }

    if (++failures < 3)
      continue;

    failures = 0;

    int updating = api->open_fn(UPDATE_PENDING_MARKER, O_RDONLY);

    if (updating >= 0) {
      api->close_fn(updating);
      continue;
    }

    pid_t daemon = daemon_pid();

    if (daemon > 0 && !api->kill_fn(daemon, 0))
      continue;

    int payload = api->open_fn(ASSETS_DIR "daemon.elf", O_RDONLY);

    if (payload < 0)
      continue;

    fd = connection(9021);

    if (fd < 0) {
      api->close_fn(payload);
      continue;
    }

    hen_log(WARN,
            "[ShellUI] The daemon is not answering; sending daemon.elf to "
            "the loader");

    char buffer[16384];
    ssize_t n;
    int ok = 1;

    while ((n = api->read_fn(payload, buffer, sizeof(buffer))) > 0 && ok) {
      size_t off = 0;

      while (off < (size_t)n) {
        ssize_t sent = api->send_fn(fd, buffer + off, n - off, 0);

        if (sent <= 0) {
          ok = 0;
          break;
        }

        off += sent;
      }
    }

    api->close_fn(fd);
    api->close_fn(payload);
    if (!ok || n != 0)
      hen_log(FAIL, "[ShellUI] Daemon relay failed");

    api->usleep_fn(5000000);
  }
}

#endif
