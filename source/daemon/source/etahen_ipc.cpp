/*
Copyright (C) 2025 etaHEN / LightningMods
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

// Ported from etaHEN's daemon IPC (include/msg.hpp).

#ifdef __PROSPERO__

#include "daemon.h"

#include "json.h"

#include "log.h"
#include "system.h"
#include "system_includes.h"

#include <dirent.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>

using json = nlohmann::json;

namespace {

constexpr uint32_t kMagic = 0xDEADBABE;
constexpr size_t kEtaMessage = 0x1000;
constexpr size_t kItemzMessage = 0x100;

enum : int32_t {
  BREW_TEST_CONNECTION = 0x9000000,
  BREW_RETURN_VALUE = 0x9000002,
  BREW_REMOUNT_FOLDER,
  BREW_ACTIVATE_DUMPER,
  BREW_STAT_CMD,
  BREW_CALC_DIR_SIZE,
  BREW_COPY_FILE,
  BREW_COPY_DIR,
  BREW_DELETE_DIR,
  BREW_UNUSED_1,
  BREW_TEST_SB_FILE,
  BREW_DAEMON_PID,
  BREW_INSTALL_THE_STORE,
  BREW_DECRYPT_DIR,
  BREW_LAST_RET,
  BREW_TESTKIT_CHECK,

  BREW_UTIL_TEST_CONNECTION = 0x8000000,
  BREW_UTIL_RETURN_VALUE = 0x8000002,
  BREW_UTIL_DAEMON_PID,
};

enum : int32_t {
  IZ_CONNECTION_TEST = 1,
  IZ_DISABLE_HOME_REDIRECT = 3,
  IZ_GAME_GET_MINS = 4,
  IZ_GAME_GET_START_TIME = 5,
  IZ_INSTALL_IF_UPDATE = 7,
};

template <size_t Size> struct Message {
  uint32_t magic;
  int32_t cmd;
  int32_t error;
  char msg[Size];
};

using EtaMessage = Message<kEtaMessage>;
using ItemzMessage = Message<kItemzMessage>;

enum class Protocol { Crit, Util, Itemz };

struct Listener {
  const char *path;
  Protocol protocol;
  const char *name;
};

constexpr Listener kListeners[] = {
    {"/system_tmp/etaHEN_crit_service", Protocol::Crit, "crit"},
    {"/system_tmp/etaHEN_util_service", Protocol::Util, "util"},
    {"/system_tmp/IPC_Socket", Protocol::Itemz, "itemz"},
};

struct Client {
  int fd;
  const Listener *listener;
};

std::atomic_int last_error{0};

std::mutex dump_lock;
bool dumper_armed = false;
int dump_option = 0;
std::string dump_path;
std::string dump_title;
std::string dumping_title_id;

std::string text_field(const json &request, const char *key) {
  auto found = request.find(key);

  if (found == request.end() || !found->is_string())
    return "";

  return found->get<std::string>();
}

bool skip_entry(const char *name) {
  return !strcmp(name, ".") || !strcmp(name, "..");
}

uint64_t tree_size(const std::string &path) {
  struct stat st;

  if (lstat(path.c_str(), &st))
    return 0;

  if (!S_ISDIR(st.st_mode))
    return (uint64_t)st.st_size;

  DIR *dir = opendir(path.c_str());
  uint64_t total = 0;

  if (!dir)
    return 0;

  while (dirent *entry = readdir(dir))
    if (!skip_entry(entry->d_name))
      total += tree_size(path + "/" + entry->d_name);

  closedir(dir);

  return total;
}

bool copy_one(const std::string &source, const std::string &target) {
  static thread_local char buffer[1 << 16];
  int in = open(source.c_str(), O_RDONLY);

  if (in < 0)
    return false;

  int out = open(target.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0777);

  if (out < 0) {
    close(in);
    return false;
  }

  bool ok = true;
  ssize_t count;

  while ((count = read(in, buffer, sizeof(buffer))) > 0)
    if (!write_all(out, buffer, (size_t)count)) {
      ok = false;
      break;
    }

  close(in);
  close(out);

  return ok && count >= 0;
}

bool copy_tree(const std::string &source, const std::string &target) {
  struct stat st;

  if (lstat(source.c_str(), &st))
    return false;

  if (!S_ISDIR(st.st_mode))
    return copy_one(source, target);

  mkdir(target.c_str(), 0777);

  DIR *dir = opendir(source.c_str());
  bool ok = true;

  if (!dir)
    return false;

  while (dirent *entry = readdir(dir))
    if (!skip_entry(entry->d_name))
      ok &=
          copy_tree(source + "/" + entry->d_name, target + "/" + entry->d_name);

  closedir(dir);

  return ok;
}

bool remove_tree(const std::string &path) {
  struct stat st;

  if (lstat(path.c_str(), &st))
    return false;

  if (!S_ISDIR(st.st_mode))
    return !unlink(path.c_str());

  if (DIR *dir = opendir(path.c_str())) {
    while (dirent *entry = readdir(dir))
      if (!skip_entry(entry->d_name))
        remove_tree(path + "/" + entry->d_name);

    closedir(dir);
  }

  return !rmdir(path.c_str());
}

bool sample_file(const std::string &path) {
  char buffer[0x1024];
  struct stat st;
  int fd = open(path.c_str(), O_RDONLY);

  if (fd < 0)
    return false;

  bool ok = !fstat(fd, &st) && read(fd, buffer, sizeof(buffer)) >= 0;

  if (ok && st.st_size > (off_t)sizeof(buffer))
    ok = lseek(fd, st.st_size / 2, SEEK_SET) >= 0 &&
         read(fd, buffer, sizeof(buffer)) >= 0 &&
         lseek(fd, st.st_size - (off_t)sizeof(buffer), SEEK_SET) >= 0 &&
         read(fd, buffer, sizeof(buffer)) >= 0;

  close(fd);

  return ok;
}

bool remount(const std::string &source, const std::string &target) {
  if (target.compare(0, 5, "/user") &&
      target.size() <= strlen("/system_ex/app/")) {
    hen_log(WARN, "[etaHEN IPC] Refused to remount onto %s", target.c_str());
    return false;
  }

  mkdir(target.c_str(), 0777);
  unmount(target.c_str(), MNT_FORCE);

  if (mount_nullfs(source.c_str(), target.c_str()))
    return true;

  hen_log(WARN, "[etaHEN IPC] nullfs %s -> %s failed: %s", source.c_str(),
          target.c_str(), strerror(errno));

  return false;
}

int launch_app(const char *title_id, const char *argv[]) {
  lnc_app_param param{};
  int user = 0;
  int result = sceUserServiceGetForegroundUser(&user);

  if (result) {
    hen_log(WARN, "[etaHEN IPC] No foreground user: 0x%x", (unsigned)result);
    return result;
  }

  param.size = sizeof(param);
  param.user_id = user;
  result = sceLncUtilLaunchApp(title_id, argv, &param);
  hen_log(INFO, "[etaHEN IPC] Launched %s: 0x%x", title_id, (unsigned)result);

  return result;
}

void *dumper_thread(void *) {
  while (true) {
    sleep(1);

    {
      std::lock_guard<std::mutex> guard(dump_lock);

      if (!dumper_armed)
        continue;
    }

    int app = sceSystemServiceGetAppIdOfRunningBigApp();
    char title_id[16] = {};

    if (app < 0 || sceSystemServiceGetAppTitleId(app, title_id) ||
        !title_id[0] || !strcmp(title_id, "ITEM00001"))
      continue;

    std::string sandbox =
        std::string("/mnt/sandbox/pfsmnt/") + title_id + "-app0/";

    if (!wait_for(120000, 1000, [&] { return path_exists(sandbox.c_str()); })) {
      hen_log(WARN, "[etaHEN IPC] %s never mounted %s, dumper stays armed",
              title_id, sandbox.c_str());
      continue;
    }

    std::string option, path, title;

    {
      std::lock_guard<std::mutex> guard(dump_lock);

      option = std::to_string(dump_option);
      path = dump_path;
      title = dump_title;
      dumping_title_id = title_id;
      dumper_armed = false;
    }

    hen_log(INFO, "[etaHEN IPC] Dumping %s (%s) to %s, option %s", title_id,
            title.c_str(), path.c_str(), option.c_str());

    const char *argv[] = {title.c_str(), path.c_str(), title_id, option.c_str(),
                          nullptr};

    launch_app("DUMP00000", argv);
  }

  return nullptr;
}

void decrypt_game(const std::string &target) {
  std::string title_id;

  {
    std::lock_guard<std::mutex> guard(dump_lock);

    title_id = dumping_title_id;
  }

  if (!title_id.empty())
    launch_app(title_id.c_str(), nullptr);

  mkdir(target.c_str(), 0777);
  sleep(6);

  int decrypted = 0;
  int failed = 0;

  decrypt_game_selfs(target, decrypted, failed);
  notify("Decryption done: %d decrypted, %d failed", decrypted, failed);
  mkdir("/data/decryption_done.log", 0777);
  launch_app("DUMP00000", nullptr);
}

void reply_eta(int fd, int32_t cmd, bool failed, const std::string &value) {
  EtaMessage out{};

  out.magic = kMagic;
  out.cmd = cmd;
  out.error = failed ? -1 : 0;
  snprintf(out.msg, sizeof(out.msg), "{\"res\":%d, \"var\":\"%s\"}",
           failed ? -1 : 0, value.empty() ? "Nothing" : value.c_str());
  send(fd, &out, sizeof(out), MSG_NOSIGNAL);
  hen_log(INFO, "[etaHEN IPC]   -> %s %s", failed ? "error" : "ok",
          value.empty() ? "Nothing" : value.c_str());
}

void reply_itemz(int fd, int32_t cmd, bool failed, const char *text) {
  ItemzMessage out{};

  out.magic = kMagic;
  out.cmd = cmd;
  out.error = failed ? 1 : 0;
  snprintf(out.msg, sizeof(out.msg), "%s", text);
  send(fd, &out, sizeof(out), MSG_NOSIGNAL);
  hen_log(INFO, "[etaHEN IPC]   -> %s %s", failed ? "error" : "ok", text);
}

void handle_crit(int fd, int32_t cmd, const char *text) {
  json request = json::parse(text, nullptr, false);

  if (!request.is_object())
    request = json::object();

  std::string path = text_field(request, "path");
  std::string dest = text_field(request, "dest");
  struct stat st;

  switch (cmd) {
  case BREW_TEST_CONNECTION:
    reply_eta(fd, BREW_RETURN_VALUE, false, "");
    return;

  case BREW_DAEMON_PID:
    reply_eta(fd, BREW_RETURN_VALUE, false, std::to_string(getpid()));
    return;

  case BREW_LAST_RET:
    reply_eta(fd, BREW_RETURN_VALUE, last_error, last_error ? "1" : "0");
    return;

  case BREW_TESTKIT_CHECK:
    reply_eta(fd, BREW_RETURN_VALUE,
              !path_exists("/system/priv/lib/libSceDeci5Ttyp.sprx"), "");
    return;

  case BREW_STAT_CMD:
    if (!path.empty() && !stat(path.c_str(), &st))
      reply_eta(fd, BREW_RETURN_VALUE, false, std::to_string(st.st_size));
    else
      reply_eta(fd, BREW_RETURN_VALUE, true, "");

    return;

  case BREW_CALC_DIR_SIZE:
    if (path.empty())
      break;

    reply_eta(fd, BREW_RETURN_VALUE, false, std::to_string(tree_size(path)));
    return;

  case BREW_COPY_FILE: {
    if (path.empty() || dest.empty())
      break;

    bool failed = !copy_one(path, dest);

    last_error = failed;
    reply_eta(fd, BREW_RETURN_VALUE, failed, "");
    return;
  }

  case BREW_COPY_DIR: {
    if (path.empty() || dest.empty())
      break;

    std::string size = std::to_string(tree_size(path));
    bool failed = !copy_tree(path, dest);

    last_error = failed;
    reply_eta(fd, BREW_RETURN_VALUE, failed, failed ? "" : size);
    return;
  }

  case BREW_DELETE_DIR:
    if (path.empty())
      break;

    reply_eta(fd, BREW_RETURN_VALUE, !remove_tree(path), "");
    return;

  case BREW_TEST_SB_FILE:
    if (path.empty())
      break;

    reply_eta(fd, BREW_RETURN_VALUE, !sample_file(path), "");
    return;

  case BREW_ACTIVATE_DUMPER: {
    std::string target = text_field(request, "dump_path");

    if (target.empty())
      break;

    auto option = request.find("dump_opt");
    std::lock_guard<std::mutex> guard(dump_lock);

    dump_path = target;
    dump_title = text_field(request, "dump_title");
    dump_option = 0;

    if (option != request.end() && option->is_number_integer())
      dump_option = option->get<int>();
    else if (option != request.end() && option->is_string())
      dump_option = atoi(option->get<std::string>().c_str());

    dumper_armed = true;
    hen_log(INFO, "[etaHEN IPC] Dumper armed for %s, option %d", target.c_str(),
            dump_option);
    reply_eta(fd, BREW_RETURN_VALUE, false, "");
    return;
  }

  case BREW_DECRYPT_DIR: {
    std::string target = text_field(request, "dest_path");

    if (target.empty())
      break;

    reply_eta(fd, BREW_RETURN_VALUE, false, "");
    decrypt_game(target);
    return;
  }

  case BREW_REMOUNT_FOLDER: {
    std::string source = text_field(request, "mount_src");
    std::string target = text_field(request, "mount_dest");

    if (source.empty() || target.empty())
      break;

    reply_eta(fd, BREW_RETURN_VALUE, !remount(source, target), "");
    return;
  }
  }

  hen_log(WARN, "[etaHEN IPC] Command 0x%X is not supported", (unsigned)cmd);
  reply_eta(fd, BREW_RETURN_VALUE, true, "");
}

void handle_util(int fd, int32_t cmd) {
  switch (cmd) {
  case BREW_UTIL_TEST_CONNECTION:
    reply_eta(fd, BREW_UTIL_RETURN_VALUE, false, "");
    return;

  case BREW_UTIL_DAEMON_PID:
    reply_eta(fd, BREW_UTIL_RETURN_VALUE, false, std::to_string(getpid()));
    return;
  }

  hen_log(WARN, "[etaHEN IPC] Utility command 0x%X is not supported",
          (unsigned)cmd);
  reply_eta(fd, BREW_UTIL_RETURN_VALUE, true, "");
}

void handle_itemz(int fd, int32_t cmd) {
  switch (cmd) {
  case IZ_CONNECTION_TEST:
  case IZ_DISABLE_HOME_REDIRECT:
  case IZ_INSTALL_IF_UPDATE:
    reply_itemz(fd, cmd, false, "");
    return;

  case IZ_GAME_GET_MINS:
  case IZ_GAME_GET_START_TIME:
    reply_itemz(fd, cmd, false, "0");
    return;
  }

  hen_log(WARN, "[etaHEN IPC] ItemzDaemon command %d is not supported", cmd);
  reply_itemz(fd, cmd, true, "");
}

void *client_thread(void *arg) {
  Client client = *static_cast<Client *>(arg);
  EtaMessage in;

  delete static_cast<Client *>(arg);

  while (true) {
    memset(&in, 0, sizeof(in));

    ssize_t count = recv(client.fd, &in, sizeof(in), 0);

    if (count <= 0)
      break;

    if (count < 12 || in.magic != kMagic) {
      hen_log(WARN, "[etaHEN IPC] %s: %zd byte(s) with magic 0x%08X",
              client.listener->name, count, in.magic);
      continue;
    }

    in.msg[sizeof(in.msg) - 1] = 0;
    hen_log(INFO, "[etaHEN IPC] %s: command 0x%X, %.300s",
            client.listener->name, (unsigned)in.cmd, in.msg);

    switch (client.listener->protocol) {
    case Protocol::Crit:
      handle_crit(client.fd, in.cmd, in.msg);
      break;

    case Protocol::Util:
      handle_util(client.fd, in.cmd);
      break;

    case Protocol::Itemz:
      handle_itemz(client.fd, in.cmd);
      break;
    }
  }

  close(client.fd);

  return nullptr;
}

void *listen_thread(void *arg) {
  const Listener *listener = static_cast<const Listener *>(arg);
  sockaddr_un address{};
  int server = socket(AF_UNIX, SOCK_STREAM, 0);

  if (server < 0) {
    hen_log(ERROR, "[etaHEN IPC] socket for %s failed: %s", listener->path,
            strerror(errno));
    return nullptr;
  }

  unlink(listener->path);
  address.sun_family = AF_UNIX;
  strncpy(address.sun_path, listener->path, sizeof(address.sun_path) - 1);

  if (bind(server, (sockaddr *)&address, SUN_LEN(&address)) ||
      listen(server, 32)) {
    hen_log(ERROR, "[etaHEN IPC] Listening on %s failed: %s", listener->path,
            strerror(errno));
    close(server);
    return nullptr;
  }

  chmod(listener->path, 0777);
  hen_log(INFO, "[etaHEN IPC] Listening on %s", listener->path);

  int fd;

  while ((fd = accept(server, nullptr, nullptr)) >= 0) {
    pthread_t thread;
    Client *client = new Client{fd, listener};

    if (pthread_create(&thread, nullptr, client_thread, client)) {
      close(fd);
      delete client;
      continue;
    }

    pthread_detach(thread);
  }

  hen_log(ERROR, "[etaHEN IPC] accept on %s failed: %s", listener->path,
          strerror(errno));
  close(server);

  return nullptr;
}

}

void start_etahen_ipc() {
  spawn_thread(dumper_thread);

  for (const Listener &listener : kListeners) {
    pthread_t thread;

    if (pthread_create(&thread, nullptr, listen_thread,
                       const_cast<Listener *>(&listener)))
      hen_log(ERROR, "[etaHEN IPC] No thread for %s", listener.path);
    else
      pthread_detach(thread);
  }
}

#endif
