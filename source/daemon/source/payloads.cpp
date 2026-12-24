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

#include "daemon.h"
#include "globals.h"
#include "log.h"
#include "payload.h"
#include "process.h"
#include "system.h"
#include "system_includes.h"

#include "xml.h"

static pid_t payload_pid(const std::string &name,
                         const std::vector<process_info> &processes);

static constexpr size_t payload_limit = 64;

static const std::vector<std::string> &payload_directories() {
  static const std::vector<std::string> directories = [] {
    std::vector<std::string> list = storage_folders("payloads");

    for (std::string &folder : list)
      folder += '/';

    list.insert(list.begin() + 1, PLUGIN_DIR);

    return list;
  }();

  return directories;
}

static std::mutex payload_list_mutex;
static std::mutex payload_process_mutex;

static bool valid_payload_name(const std::string &name) {
  if (name.empty() || name.size() > 255 ||
      name.find('/') != std::string::npos ||
      name.find('?') != std::string::npos ||
      name.find('\0') != std::string::npos)
    return false;

  return payload_extension(file_extension(name));
}

static bool hen_boot_payload(const std::string &path) {
  if (strcasecmp(base_name(path).c_str(), "payload.bin"))
    return false;

  MappedFile image(path, 0);

  return image_release(image.data, image.size).build >= 0;
}

static bool usable_payload(const std::string &path) {
  struct stat st {};

  return !lstat(path.c_str(), &st) && S_ISREG(st.st_mode) && st.st_size > 0 &&
         !hen_boot_payload(path);
}

static std::string payload_path(const std::string &name) {
  for (const std::string &directory : payload_directories())
    if (usable_payload(directory + name))
      return directory + name;

  for (const std::string &path : found_payloads())
    if (base_name(path) == name && usable_payload(path))
      return path;

  return {};
}

static std::map<std::string, std::string> payload_catalogue() {
  std::map<std::string, std::string> catalogue;

  mkdir(PAYLOAD_DIR, 0777);

  for (const std::string &path : payload_directories()) {
    std::vector<std::string> names;

    list_dir(path, names);

    for (const std::string &name : names)
      if (valid_payload_name(name) && !catalogue.count(name) &&
          usable_payload(path + name))
        catalogue[name] = path + name;
  }

  for (const std::string &path : found_payloads()) {
    const std::string name = base_name(path);

    if (valid_payload_name(name) && !catalogue.count(name) &&
        usable_payload(path))
      catalogue[name] = path;
  }

  while (catalogue.size() > payload_limit)
    catalogue.erase(std::prev(catalogue.end()));

  return catalogue;
}

static std::vector<std::string> payload_files() {
  std::vector<std::string> files;

  for (const auto &entry : payload_catalogue())
    files.push_back(entry.first);

  return files;
}

std::string list_payloads() {
  std::lock_guard<std::mutex> lock(payload_list_mutex);

  tinyxml2::XMLDocument doc;
  auto *root = doc.NewElement("payloads");

  doc.InsertEndChild(root);

  const auto processes = proc_list();

  init_payload_ini();

  const std::vector<payload_entry> entries = payload_entries();
  const std::map<std::string, std::string> catalogue = payload_catalogue();
  std::vector<std::string> names;

  for (const auto &entry : catalogue)
    names.push_back(entry.first);

  for (const auto &name : sort_payloads(names)) {
    const auto known = catalogue.find(name);

    if (known == catalogue.end())
      continue;

    auto *item = doc.NewElement("payload");

    item->SetAttribute("name", name.c_str());
    item->SetAttribute("path", known->second.c_str());
    item->SetAttribute("autoload", entry_auto(entries, name));

    pid_t pid = payload_pid(name, processes);

    item->SetAttribute("running", pid > 0);

    if (pid > 0)
      item->SetAttribute("pid", pid);

    root->InsertEndChild(item);
  }

  tinyxml2::XMLPrinter printer;

  doc.Print(&printer);

  return printer.CStr();
}

bool set_payload_autoload(const std::string &name, bool enabled) {
  if (!valid_payload_name(name) || payload_path(name).empty())
    return false;

  {
    std::lock_guard<std::mutex> lock(payload_list_mutex);

    if (!set_payload_auto(name, enabled))
      return false;
  }

  if (!enabled)
    return true;

  if (payload_pid(name, proc_list()) <= 0) {
    std::string message;

    if (!set_payload_running(name, 1, message))
      hen_log(WARN,
              "[Payload] Autoload switched on for %s but it did not start (%s)",
              name.c_str(), message.c_str());
  }

  return true;
}

bool set_payload_order(const std::string &names) {
  std::lock_guard<std::mutex> lock(payload_list_mutex);

  std::vector<std::string> order;
  size_t start = 0;

  while (start <= names.size()) {
    size_t end = names.find('\n', start);

    if (end == std::string::npos)
      end = names.size();

    std::string name = names.substr(start, end - start);

    start = end + 1;

    if (!name.empty() && name.back() == '\r')
      name.pop_back();

    if (name.empty())
      continue;

    if (!valid_payload_name(name) ||
        std::find(order.begin(), order.end(), name) != order.end())
      return false;

    order.push_back(name);
  }

  if (order.empty() || order.size() > payload_limit || !save_order(order))
    return false;

  return true;
}

MappedFile::MappedFile(const std::string &path, int flags) {
  int fd = open(path.c_str(), O_RDONLY | flags);

  if (fd < 0) {
    hen_log(ERROR, "[File] Unable to open %s: errno=%d", path.c_str(), errno);

    return;
  }

  struct stat st {};

  if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0) {
    void *image =
        mmap(nullptr, st.st_size, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);

    if (image != MAP_FAILED) {
      data = static_cast<uint8_t *>(image);
      size = st.st_size;
    } else {
      hen_log(ERROR, "[File] Unable to map %s: errno=%d", path.c_str(), errno);
    }
  } else {
    hen_log(WARN, "[File] %s is not a readable regular file of a usable size",
            path.c_str());
  }

  close(fd);
}

MappedFile::~MappedFile() {
  if (data)
    munmap(data, size);
}

template <typename Relay> static pid_t launch_through_loader(Relay relay) {
  pid_t loader = find_proc_by_name("elfldr.elf");

  if (loader <= 0) {
    hen_log(ERROR,
            "[Payload] elfldr.elf is not running; the payload was not sent");
    return -1;
  }

  const auto before = proc_list();

  if (!relay())
    return -1;

  for (unsigned i = 0; i < 20; ++i) {
    usleep(100000);

    for (const process_info &process : proc_list()) {
      if (process.process_id == getpid() ||
          (process.parent_id != loader && process.name != "Payload"))
        continue;

      bool known = false;

      for (const process_info &old : before)
        known |= same_instance(old, process);

      if (!known)
        return process.process_id;
    }
  }

  hen_log(ERROR,
          "[Payload] The loader (PID %d) took the payload but no new process "
          "appeared within 2 seconds",
          (int)loader);

  return -1;
}

#ifdef __ORBIS__

struct PayloadProcess {
  uint64_t magic;
  int64_t pid, born;
  char name[256];
};

static constexpr uint64_t process_magic = 0x4e48504c50494431ULL;

static std::string pid_path(const std::string &name) {
  char path[128];

  snprintf(path, sizeof(path), PAYLOAD_TMP "nexhen-payload-%016llx.pid",
           (unsigned long long)fnv_hash(name.data(), name.size()));
  return path;
}

static pid_t payload_pid(const std::string &name,
                         const std::vector<process_info> &processes) {
  const std::string path = pid_path(name);

  int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW);

  if (fd < 0)
    return -1;

  PayloadProcess record{};
  ssize_t size = read(fd, &record, sizeof(record));

  close(fd);

  if (size == sizeof(record) && record.magic == process_magic &&
      memchr(record.name, 0, sizeof(record.name)) && name == record.name &&
      record.pid > 1 && record.pid != getpid()) {
    process_info noted;

    noted.process_id = (pid_t)record.pid;
    noted.born_microseconds = record.born;

    for (const process_info &process : processes)
      if (same_instance(noted, process))
        return process.process_id;
  }

  unlink(path.c_str());

  return -1;
}

static int record_payload(const std::string &name, pid_t pid) {
  for (const process_info &process : proc_list()) {
    if (process.process_id != pid)
      continue;

    PayloadProcess record{process_magic, pid, process.born_microseconds, {0}};

    memcpy(record.name, name.c_str(), name.size() + 1);

    return write_asset(pid_path(name).c_str(),
                       reinterpret_cast<const uint8_t *>(&record),
                       sizeof(record))
               ? 1
               : -1;
  }

  return 0;
}

static pid_t launch_image(const uint8_t *data, size_t size,
                          std::string &message) {
  pid_t pid = -1;

  if (is_self_header(data, size) ||
      (is_elf_header(data, size) && !is_legacy_elf(data, size))) {
    pid = launch_through_loader([&] { return relay_elf(data, size); });
  } else {
    if (ensure_binldr())
      pid = launch_through_loader([&] { return relay_bin(data, size); });
  }

  if (pid <= 0)
    message = find_proc_by_name("elfldr.elf") > 0
                  ? "The loader did not start the payload"
                  : "Turn on ELF Loader in the toolbox to start payloads";

  return pid;
}

static pid_t launch(const std::string &, const MappedFile &image,
                    std::string &message) {
  return launch_image(image.data, image.size, message);
}

static bool forward_payload(const std::string &name, const uint8_t *data,
                            size_t size, std::string &message) {
  if (!data || !size || name.find('/') != std::string::npos) {
    message = "Invalid payload";
    return false;
  }

  if (launch_image(data, size, message) <= 0)
    return false;

  message = "1";

  return true;
}

#endif

#ifdef __PROSPERO__

static std::string pid_path(const std::string &name) {
  return PAYLOAD_TMP + name + ".pid";
}

static int record_payload(const std::string &name, pid_t pid) {
  hen_tmp_prepare();

  FILE *f = fopen(pid_path(name).c_str(), "w");

  if (!f)
    return -1;

  fprintf(f, "%d", pid);

  return fclose(f) == 0 ? 1 : -1;
}

static pid_t payload_pid(const std::string &name,
                         const std::vector<process_info> &processes) {
  pid_t recorded = -1;

  if (FILE *f = fopen(pid_path(name).c_str(), "r")) {
    if (fscanf(f, "%d", &recorded) != 1)
      recorded = -1;

    fclose(f);
  }

  pid_t named = -1;

  for (const process_info &process : processes) {
    if (recorded > 0 && process.process_id == recorded)
      return recorded;

    if (process.name == name)
      named = process.process_id;
  }

  if (named > 0)
    record_payload(name, named);
  else
    remove(pid_path(name).c_str());

  return named;
}

static pid_t launch(const std::string &name, const MappedFile &image,
                    std::string &message) {
  const bool self = is_self_header(image.data, image.size);
  pid_t pid = self ? launch_through_loader(
                         [&] { return relay_elf(image.data, image.size); })
                   : spawn_payload(name.c_str(), image.data, image.size);

  if (pid <= 0)
    message = self && find_proc_by_name("elfldr.elf") <= 0
                  ? "Turn on ELF Loader in the toolbox to start SELF payloads"
                  : "The payload could not be started";

  return pid;
}

static bool forward_payload(const std::string &name, const uint8_t *data,
                            size_t size, std::string &message) {
  if (!data || !size || name.find('/') != std::string::npos) {
    message = "Invalid payload";
    return false;
  }

  std::vector<uint8_t> image(data, data + size);
  const bool self = is_self_header(data, size);

  if (!self && !elf_valid(image.data(), image.size())) {
    message = "Only ELF and SELF payloads can be started on PS5";
    return false;
  }

  pid_t pid = self ? launch_through_loader(
                         [&] { return relay_elf(image.data(), image.size()); })
                   : spawn_payload(name.c_str(), image.data(), image.size());

  if (pid <= 0) {
    message = "The payload could not be started";
    return false;
  }

  hen_log(PASS, "[Payload] Started %s as PID %d", name.c_str(), pid);
  message = "Started " + name + " as PID " + std::to_string(pid);

  return true;
}

#endif

static bool switch_payload(const std::string &name, int wanted,
                           std::string &message) {
  std::lock_guard<std::mutex> lock(payload_process_mutex);

  if (!valid_payload_name(name)) {
    message = "Invalid payload filename";
    return false;
  }

  pid_t pid = payload_pid(name, proc_list());
  bool start = wanted < 0 ? pid <= 0 : wanted != 0;

  if (!start) {
    if (pid > 0 && kill(pid, SIGKILL) && errno != ESRCH) {
      hen_log(ERROR, "[Payload] Could not stop %s (PID %d): errno=%d",
              name.c_str(), (int)pid, errno);
      message = "Cannot stop payload";
      return false;
    }

    for (unsigned i = 0; pid > 0 && i < 20; ++i) {
      pid = payload_pid(name, proc_list());

      if (pid > 0)
        usleep(50000);
    }

    message = pid > 0 ? "Payload has not exited yet" : "0";

    return pid <= 0;
  }

  if (pid > 0) {
    message = "1";
    return true;
  }

  MappedFile image(payload_path(name), O_NOFOLLOW);

  if (!image.data) {
    message = "Cannot open payload";
    return false;
  }

  pid = launch(name, image, message);

  if (pid <= 0)
    return false;

  int recorded = record_payload(name, pid);

  if (recorded < 0) {
    hen_log(ERROR,
            "[Payload] Could not record PID %d for %s; stopping it again",
            (int)pid, name.c_str());
    kill(pid, SIGKILL);
    message = "Cannot save payload process identity";
    return false;
  }

  if (recorded)
    hen_log(PASS, "[Payload] Started %s pid=%d", name.c_str(), pid);

  message = recorded ? "1" : "0";

  return true;
}

bool set_payload_running(const std::string &name, int wanted,
                         std::string &message) {
  if (!switch_payload(name, wanted, message))
    return false;

  if (message != "1" || !wanted)
    return true;

  for (unsigned i = 0; i < 20; ++i) {
    if (payload_pid(name, proc_list()) > 0) {
      usleep(50000);
      continue;
    }

    hen_log(INFO, "[Payload] %s ran and exited", name.c_str());
    notify("%s ran and finished", name.c_str());
    message = "0";
    break;
  }

  return true;
}

bool launch_payload(const std::string &name, const std::string &requested,
                    std::string &message) {
  if (requested.empty() || requested.front() != '/') {
    message = "Invalid payload path";
    return false;
  }

  std::string path = requested;

#ifdef __PROSPERO__
  if (path.starts_with("/data/"))
    path = "/user" + path;
#endif

  if (path == payload_path(name))
    return set_payload_running(name, -1, message);

  MappedFile image(path, 0);

  if (!image.data) {
    message = "Cannot read payload path";
    return false;
  }

  return forward_payload(name, image.data, image.size, message);
}

static void autoload() {
  init_payload_ini();
  await_storage_scan();

  const std::vector<payload_entry> entries = payload_entries();

  for (const std::string &name : sort_payloads(payload_files())) {
    if (!entry_auto(entries, name))
      continue;

    pid_t running = payload_pid(name, proc_list());

    if (running > 0) {
      hen_log(DEBUG, "[Payload] Autoload skips %s: already running as PID %d",
              name.c_str(), (int)running);
      continue;
    }

    std::string message;

    if (!switch_payload(name, 1, message))
      hen_log(FAIL, "[Payload] Autoload %s failed (%s)", name.c_str(),
              message.c_str());

#ifdef __PROSPERO__
    sleep(1);
#endif
  }
}

#ifdef __PROSPERO__

void autoload_payloads() { autoload(); }

#endif

#ifdef __ORBIS__

static std::atomic_bool autoload_pending{false};

void autoload_payloads() { autoload_pending = true; }

void run_pending_autoload() {
  static unsigned ticks;

  if (ticks < 5) {
    ++ticks;
    return;
  }

  if (autoload_pending.exchange(false))
    autoload();
}

#endif
