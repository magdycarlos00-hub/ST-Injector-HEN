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

#ifdef __PROSPERO__

#include "config.h"
#include "ipc.h"
#include "log.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

#include "core.h"

#include "nineS_client.hpp"

#include <dirent.h>

void register_thread(pthread_t t) {
  FILE *f = fopen(THREAD_REGISTRY, "a");

  if (!f)
    return;

  fprintf(f, "%lu\n", (unsigned long)t);
  fclose(f);
}

void kill_threads() {
  FILE *f = fopen(THREAD_REGISTRY, "r");

  if (!f)
    return;

  std::vector<pthread_t> threads;
  unsigned long tid;

  while (fscanf(f, "%lu", &tid) == 1) {
    threads.push_back((pthread_t)tid);
    pthread_cancel((pthread_t)tid);
  }

  fclose(f);
  remove(THREAD_REGISTRY);

  for (int step = 0; step < 200; ++step) {
    bool alive = false;

    for (pthread_t thread : threads)
      alive = alive || !pthread_kill(thread, 0);

    if (!alive)
      return;

    usleep(10000);
  }

  hen_log(WARN, "[Unload] An earlier worker thread did not stop in 2 s");
}

void unload_previous_images() {
  DIR *dir = opendir(SYS_TMP);

  if (!dir)
    return;

  std::vector<std::string> records;

  while (dirent *entry = readdir(dir)) {
    std::string name = entry->d_name;

    if (!name.rfind("shellui_image_", 0))
      records.push_back(SYS_TMP + name);
  }

  closedir(dir);

  const uintptr_t self = (uintptr_t)&unload_previous_images;
  bool settled = false;

  for (const std::string &path : records) {
    FILE *file = fopen(path.c_str(), "r");

    if (!file)
      continue;

    int pid = 0;
    unsigned long base = 0, support = 0, stager = 0, data = 0, stop = 0;
    size_t size = 0, support_size = 0, stager_size = 0, data_size = 0;
    const bool read =
        fscanf(file, "%d %lx %zx %lx %zx %lx %zx %lx %zx %lx", &pid, &base,
               &size, &support, &support_size, &stager, &stager_size, &data,
               &data_size, &stop) == 10;

    fclose(file);

    if (!read || pid != (int)getpid()) {
      remove(path.c_str());
      continue;
    }

    ElfImage image;

    image.pid = pid;
    image.base = (intptr_t)base;
    image.size = size;
    image.support = (intptr_t)support;
    image.support_size = support_size;
    image.stager = (intptr_t)stager;
    image.stager_size = stager_size;
    image.data = (intptr_t)data;
    image.data_size = data_size;
    image.stop = (intptr_t)stop;

    if (self >= (uintptr_t)image.base &&
        self - (uintptr_t)image.base < image.size)
      continue;

    if (!settled) {
      usleep(300000);
      settled = true;
    }

    nines_unload_local(image);
    remove(path.c_str());
  }
}

#endif
