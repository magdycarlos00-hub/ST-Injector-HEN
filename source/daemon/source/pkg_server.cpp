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

#include "config.h"
#include "daemon.h"
#include "globals.h"
#include "log.h"
#include "pkg.h"
#include "system.h"
#include "system_includes.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <climits>
#include <memory>
#include <mutex>
#include <poll.h>
#include <pthread.h>
#include <sys/mman.h>

extern "C" const char _binary_index_html_start[], _binary_index_html_end[];

constexpr uint16_t server_port = NEXHEN_PKG_PORT;

constexpr size_t target_limit = 1023;

std::atomic_bool stopping{true};
static std::atomic_int upload_threads{0};

static std::string jesc(const std::string &s) {
  std::string o;

  o.reserve(s.size() + 8);

  for (char c : s) {
    switch (c) {
    case '"':
      o += "\\\"";
      break;

    case '\\':
      o += "\\\\";
      break;

    case '\n':
      o += "\\n";
      break;

    case '\r':
      o += "\\r";
      break;

    case '\t':
      o += "\\t";
      break;

    default:
      if ((unsigned char)c < 0x20) {
        char b[8];

        snprintf(b, sizeof(b), "\\u%04x", (unsigned)(unsigned char)c);
        o += b;
      } else {
        o += c;
      }
    }
  }

  return o;
}

static std::string url_decode(const std::string &s) {
  std::string o;

  o.reserve(s.size());

  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '%' && i + 2 < s.size()) {
      int hi = 0, lo = 0;

      if (sscanf(s.substr(i + 1, 2).c_str(), "%1x%1x", &hi, &lo) == 2) {
        o += (char)((hi << 4) | lo);
        i += 2;
        continue;
      }
    }

    o += s[i];
  }

  return o;
}

static std::string query_param(const std::string &query,
                               const std::string &key) {
  size_t pos = 0;

  while (pos < query.size()) {
    size_t amp = query.find('&', pos);
    std::string pair = query.substr(pos, amp - pos);
    size_t eq = pair.find('=');

    if (eq != std::string::npos && pair.substr(0, eq) == key)
      return url_decode(pair.substr(eq + 1));

    if (amp == std::string::npos)
      break;

    pos = amp + 1;
  }

  return "";
}

bool remote_target(const std::string &s) {
  return s.starts_with("http://") || s.starts_with("https://");
}

bool valid_target(const std::string &s) {
  if (s.empty() || s.size() > target_limit)
    return false;

  for (unsigned char c : s)
    if (c < 32 || c == 127)
      return false;

  if (remote_target(s))
    return s.find(' ') == std::string::npos && s.size() > 8;

  return s[0] == '/' && s.size() > 4 &&
         !strcasecmp(s.c_str() + s.size() - 4, ".pkg");
}

static std::string upload_name(const std::string &requested) {
  std::string name = requested.substr(requested.find_last_of("/\\") + 1);

  if (name.empty() || name.size() > 200 || name[0] == '.' ||
      !valid_target(std::string(PKGS_DIR) + name))
    return "";

  return name;
}

static bool delete_after_enabled() {
  return config_enabled("pkg.delete_after");
}

bool is_pkg_handoff(const std::string &raw) {
  size_t i = raw.find_first_not_of(" \t\r\n");

  if (i == std::string::npos)
    return false;

  return raw[i] == '{' || raw.compare(i, 7, "http://") == 0 ||
         raw.compare(i, 8, "https://") == 0;
}

static std::string extract_pkg_url(const std::string &raw) {
  std::string body = raw;

  size_t header_end = body.find("\r\n\r\n");

  if (header_end != std::string::npos)
    body = body.substr(header_end + 4);

  size_t nul = body.find('\0');

  if (nul != std::string::npos)
    body = body.substr(0, nul);

  body = trim_text(body);

  if (body.empty())
    return "";

  size_t key = body.find("\"url\"");

  if (key != std::string::npos) {
    size_t colon = body.find(':', key + 5);

    if (colon != std::string::npos) {
      size_t open = body.find('"', colon + 1);

      if (open != std::string::npos) {
        size_t close = body.find('"', open + 1);

        if (close != std::string::npos)
          return trim_text(body.substr(open + 1, close - open - 1));
      }
    }
  }

  if (body.front() == '{') {
    size_t close = body.rfind('}');

    if (close != std::string::npos && close > 0)
      body = body.substr(1, close - 1);

    body = trim_text(body);

    if (!body.empty() && body.front() == '"')
      body.erase(body.begin());

    if (!body.empty() && body.back() == '"')
      body.pop_back();

    return trim_text(body);
  }

  return body;
}

static const char *state_name(QState s) {
  switch (s) {
  case QState::Paused:
    return "paused";

  case QState::Uploading:
    return "uploading";

  case QState::Installing:
    return "installing";

  case QState::Done:
    return "done";

  case QState::Error:
    return "error";

  default:
    return "waiting";
  }
}

struct QItem {
  int id = 0;
  std::string label;
  std::string target;
  std::string local_path;
  bool is_upload = false;
  QState state = QState::Waiting;
  uint64_t sent = 0;
  uint64_t size = 0;
  double pct = 0;
  std::string msg;

  bool cancel_req = false;
  bool pause_req = false;
};

static std::mutex g_mtx;
static std::vector<QItem> g_queue;
static int g_next_id = 1;

using MtxGuard = std::lock_guard<std::mutex>;

static bool finished_state(QState s) {
  return s == QState::Done || s == QState::Error;
}

static int add_item(const std::string &label, const std::string &target,
                    QState state, bool is_upload, const std::string &local_path,
                    uint64_t size) {
  MtxGuard lk(g_mtx);
  QItem it;

  it.id = g_next_id++;
  it.label = label.empty() ? target : label;
  it.target = target;
  it.local_path = local_path;
  it.is_upload = is_upload;
  it.state = state;
  it.size = size;
  g_queue.push_back(it);

  return it.id;
}

static QItem *find_item(int id) {
  for (auto &it : g_queue)
    if (it.id == id)
      return &it;

  return nullptr;
}

bool item_exists(int id) {
  MtxGuard lk(g_mtx);

  return find_item(id) != nullptr;
}

static void set_sent(int id, uint64_t sent) {
  MtxGuard lk(g_mtx);

  if (QItem *it = find_item(id))
    it->sent = sent;
}

void set_state(int id, QState st, const std::string &msg) {
  MtxGuard lk(g_mtx);
  QItem *it = find_item(id);

  if (!it)
    return;

  if (it->cancel_req && finished_state(st)) {
    g_queue.erase(g_queue.begin() + (it - g_queue.data()));
    return;
  }

  it->state = st;

  if (!msg.empty())
    it->msg = msg;

  if (st == QState::Done)
    it->pct = 100;
}

void set_pct(int id, double pct) {
  MtxGuard lk(g_mtx);

  if (QItem *it = find_item(id))
    it->pct = pct;
}

static std::string state_json() {
  MtxGuard lk(g_mtx);
  std::string s = "{\"deleteAfter\":";

  s += delete_after_enabled() ? "true" : "false";
  s += ",\"items\":[";

  for (size_t i = 0; i < g_queue.size(); i++) {
    const QItem &it = g_queue[i];
    char pct[32];

    snprintf(pct, sizeof(pct), "%.1f", it.pct);

    if (i)
      s += ',';

    s += "{\"id\":" + std::to_string(it.id);
    s += ",\"label\":\"" + jesc(it.label) + "\"";
    s += ",\"target\":\"" + jesc(it.target) + "\"";
    s += ",\"state\":\"" + std::string(state_name(it.state)) + "\"";
    s += ",\"sent\":" + std::to_string((unsigned long long)it.sent);
    s += ",\"size\":" + std::to_string((unsigned long long)it.size);
    s += ",\"pct\":" + std::string(pct);
    s += ",\"msg\":\"" + jesc(it.msg) + "\"}";
  }

  s += "]}";

  return s;
}

static std::string status_field(const std::string &s) {
  std::string o = s;

  for (char &c : o)
    if (c == '\t' || c == '\n' || c == '\r')
      c = ' ';

  return o;
}

std::string pkg_queue_status() {
  MtxGuard lk(g_mtx);

  std::string out;

  for (const QItem &it : g_queue) {
    double progress = it.pct;

    if (it.state == QState::Uploading && it.size)
      progress = (double)it.sent / (double)it.size * 100.0;

    char pct[32];

    snprintf(pct, sizeof(pct), "%.1f", progress);

    out += state_name(it.state);
    out += '\t';
    out += pct;
    out += '\t';
    out += status_field(it.target);
    out += '\t';
    out += status_field(it.msg);
    out += '\n';
  }

  return out;
}

void remove_item(int id) {
  MtxGuard lk(g_mtx);

  for (auto it = g_queue.begin(); it != g_queue.end(); ++it) {
    if (it->id == id) {
      g_queue.erase(it);
      return;
    }
  }
}

static bool requeue_locked(QItem &it) {
  if (it.is_upload && !it.local_path.empty() &&
      !path_exists(it.local_path.c_str()))
    return false;

  it.state = QState::Waiting;
  it.pct = 0;
  it.msg.clear();
  it.cancel_req = false;
  it.pause_req = false;

  return true;
}

static bool retry_item(int id) {
  MtxGuard lk(g_mtx);
  QItem *it = find_item(id);

  if (!it || !finished_state(it->state))
    return false;

  return requeue_locked(*it);
}

static void pause_item(int id) {
  MtxGuard lk(g_mtx);
  QItem *it = find_item(id);

  if (!it)
    return;

  if (it->state == QState::Waiting)
    it->state = QState::Paused;
  else if (it->state == QState::Installing)
    it->pause_req = true;
}

static void resume_item(int id) {
  MtxGuard lk(g_mtx);
  QItem *it = find_item(id);

  if (!it)
    return;

  bool active = it->pause_req;

  it->pause_req = false;

  if (it->state == QState::Paused && !active)
    it->state = QState::Waiting;
}

static bool started(const QItem &it) {
  return it.state == QState::Installing ||
         (it.state == QState::Paused && it.pause_req);
}

static bool cancel_item(int id) {
  MtxGuard lk(g_mtx);
  QItem *it = find_item(id);

  if (!it)
    return false;

  if (started(*it)) {
    it->cancel_req = true;
    it->msg = "Cancelling...";
    return false;
  }

  for (auto i = g_queue.begin(); i != g_queue.end(); ++i) {
    if (i->id == id) {
      g_queue.erase(i);
      return true;
    }
  }

  return false;
}

static bool drop_locked(std::vector<QItem>::iterator &it) {
  if (started(*it)) {
    it->cancel_req = true;
    it->msg = "Cancelling...";
    ++it;

    return false;
  }

  it = g_queue.erase(it);
  return true;
}

bool pkg_queue_remove(const std::string &target) {
  MtxGuard lk(g_mtx);

  for (auto it = g_queue.begin(); it != g_queue.end(); ++it) {
    if (it->target != target)
      continue;

    drop_locked(it);

    return true;
  }

  return false;
}

size_t pkg_queue_clear() {
  MtxGuard lk(g_mtx);
  size_t count = g_queue.size();

  for (auto it = g_queue.begin(); it != g_queue.end();)
    drop_locked(it);

  return count;
}

void item_requests(int id, bool *cancel, bool *pause) {
  MtxGuard lk(g_mtx);

  if (QItem *it = find_item(id)) {
    *cancel = it->cancel_req;
    *pause = it->pause_req;
  }
}

static void clear_finished() {
  MtxGuard lk(g_mtx);

  for (auto it = g_queue.begin(); it != g_queue.end();) {
    if (finished_state(it->state))
      it = g_queue.erase(it);
    else
      ++it;
  }
}

bool wait_while_paused(int id) {
  while (item_exists(id) && !stopping) {
    bool c = false, p = false;

    item_requests(id, &c, &p);

    if (c)
      return false;

    if (!p)
      return true;

    sleep(1);
  }

  return false;
}

static void *worker_thread(void *) {
  while (!stopping) {
    int id = -1;
    std::string target, label, local;
    bool is_upload = false;

    {
      MtxGuard lk(g_mtx);

      for (auto &it : g_queue) {
        if (it.state == QState::Waiting) {
          it.state = QState::Installing;
          id = it.id;
          target = it.target;
          label = it.label;
          local = it.local_path;
          is_upload = it.is_upload;
          break;
        }
      }
    }

    if (id == -1) {
      sleep(1);
      continue;
    }

    bool finished = run_install(id, target, label);

    if (finished && is_upload && !local.empty() && delete_after_enabled()) {
      remove(local.c_str());
      hen_log(INFO, "[PKG] Removed %s after its install", local.c_str());
    }
  }

  return nullptr;
}

bool install_pkg(const std::string &target, bool *already_queued,
                 std::string *message) {
  auto say = [&](const char *text) {
    if (message)
      *message = text;
  };

  if (already_queued)
    *already_queued = false;

  if (!valid_target(target)) {
    say("Expected an absolute .pkg path or an http(s) link");
    return false;
  }

  {
    MtxGuard lk(g_mtx);

    for (QItem &it : g_queue) {
      if (it.target != target)
        continue;

      if (!finished_state(it.state)) {
        if (already_queued)
          *already_queued = true;

        say("Already queued");

        return true;
      }

      if (!requeue_locked(it)) {
        hen_log(WARN, "[PKG] Cannot queue %s again: the uploaded file is gone",
                target.c_str());
        say("The uploaded file is no longer on the console");
        return false;
      }

      say("Queued");

      return true;
    }
  }

  add_item(base_name(target), target, QState::Waiting, false, "", 0);
  hen_log(INFO, "[PKG] Queued %s", target.c_str());
  say("Queued");

  return true;
}

size_t install_pkgs_in(std::string folder, size_t *found) {
  while (folder.size() > 1 && folder.back() == '/')
    folder.pop_back();

  folder += '/';

  const std::string list = find_packages(), own = PKGS_DIR;
  size_t seen = 0, queued = 0;

  for (size_t at = 0; at < list.size();) {
    size_t end = list.find('\n', at);

    if (end == std::string::npos)
      end = list.size();

    const std::string path =
        list.substr(at, std::min(end, list.find('\t', at)) - at);

    at = end + 1;

    if (!path.starts_with(folder) ||
        (folder.size() < own.size() && path.starts_with(own)))
      continue;

    seen++;

    bool done = false;

    {
      MtxGuard lk(g_mtx);

      for (const QItem &it : g_queue)
        done |= it.target == path && it.state == QState::Done;
    }

    bool already = false;

    if (!done && install_pkg(path, &already) && !already)
      queued++;
  }

  if (found)
    *found = seen;

  return queued;
}

static void http_send(int c, int code, const char *ctype,
                      const std::string &body) {
  const char *status = code == 200   ? "OK"
                       : code == 403 ? "Forbidden"
                       : code == 404 ? "Not Found"
                                     : "Bad Request";
  char header[256];
  int n = snprintf(header, sizeof(header),
                   "HTTP/1.1 %d %s\r\n"
                   "Content-Type: %s\r\n"
                   "Content-Length: %zu\r\n"
                   "Cache-Control: no-store\r\n"
                   "Connection: close\r\n\r\n",
                   code, status, ctype, body.size());

  send_all(c, header, (size_t)n);
  send_all(c, body.data(), body.size());
}

static void http_error(int c, int code, const std::string &error) {
  http_send(c, code, "application/json",
            "{\"status\":\"fail\",\"error\":\"" + jesc(error) + "\"}");
}

bool handle_pkg_handoff(int fd, const std::string &raw) {
  std::string target = extract_pkg_url(raw);

  bool already = false;
  bool ok = install_pkg(target, &already);

  const char *verdict = "rejected";

  if (ok)
    verdict = already ? "already queued" : "queued";

  hen_log(INFO, "[PKG] Handoff: '%s' -> %s", target.c_str(), verdict);

  http_send(fd, 200, "application/json",
            ok ? "{ \"res\" : \"0\" }" : "{ \"res\" : \"1\" }");

  return ok;
}

static bool starts_with_method(const std::string &b) {
  static const char *verbs[] = {"GET ", "POST ",    "HEAD ",
                                "PUT ", "OPTIONS ", "DELETE "};

  for (const char *v : verbs)
    if (b.starts_with(v))
      return true;

  return false;
}

static std::string header_value(const std::string &headers, const char *name) {
  std::string lower = headers;

  for (char &ch : lower)
    ch = (char)tolower((unsigned char)ch);

  const std::string key = std::string("\r\n") + name + ":";
  size_t at = lower.find(key);

  if (at == std::string::npos)
    return "";

  at += key.size();

  size_t end = headers.find("\r\n", at);

  return trim_text(
      headers.substr(at, end == std::string::npos ? end : end - at));
}

struct Request {
  std::string method, path, query, origin, host, body;
  uint64_t length = 0;
};

static std::string json_string_after(const std::string &body, const char *key) {
  size_t at = body.find(std::string("\"") + key + "\"");

  if (at == std::string::npos)
    return "";

  at = body.find(':', at);

  if (at == std::string::npos)
    return "";

  at = body.find('"', at);

  if (at == std::string::npos)
    return "";

  std::string out;

  for (size_t i = at + 1; i < body.size(); ++i) {
    char c = body[i];

    if (c == '"')
      return out;

    if (c != '\\' || i + 1 >= body.size()) {
      out += c;
      continue;
    }

    c = body[++i];

    if (c == 'n')
      out += '\n';
    else if (c == 't')
      out += '\t';
    else if (c == 'r')
      out += '\r';
    else if (c == 'u' && i + 4 < body.size()) {
      unsigned code =
          (unsigned)strtoul(body.substr(i + 1, 4).c_str(), nullptr, 16);

      i += 4;

      if (code < 0x80) {
        out += (char)code;
      } else if (code < 0x800) {
        out += (char)(0xC0 | (code >> 6));
        out += (char)(0x80 | (code & 0x3F));
      } else {
        out += (char)(0xE0 | (code >> 12));
        out += (char)(0x80 | ((code >> 6) & 0x3F));
        out += (char)(0x80 | (code & 0x3F));
      }
    } else
      out += c;
  }

  return "";
}

static void read_body(int c, Request &rq, size_t limit) {
  while (rq.body.size() < rq.length && rq.body.size() < limit) {
    char tmp[4096];
    ssize_t r = recv(c, tmp, sizeof(tmp), 0);

    if (r <= 0)
      break;

    rq.body.append(tmp, (size_t)r);
  }
}

struct UploadJob {
  int fd, id;
  std::string path, prefix;
  uint64_t size;
};

static void *upload_thread(void *argument) {
  std::unique_ptr<UploadJob> job(static_cast<UploadJob *>(argument));
  const std::string part = job->path + ".part";
  std::string error;

  mkdir(PKGS_DIR, 0777);

  int out = open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0777);

  if (out < 0)
    error = "Cannot create the package file: " + std::string(strerror(errno));

  auto store = [&](const char *data, size_t count) {
    if (write_all(out, data, count))
      return true;

    error = "Cannot write the package: " + std::string(strerror(errno));

    return false;
  };

  uint64_t received = 0;

  if (error.empty() && !job->prefix.empty() &&
      store(job->prefix.data(), job->prefix.size()))
    received = job->prefix.size();

  set_sent(job->id, received);

  std::vector<char> buffer(1 << 20);
  const uint64_t report_every = 4u << 20;
  uint64_t next_report = received + report_every;
  time_t last = time(nullptr);

  while (error.empty() && received < job->size) {
    if (stopping) {
      error = "The package service is stopping";
      break;
    }

    pollfd p{job->fd, POLLIN, 0};
    int rc = poll(&p, 1, 250);

    if (rc < 0 && errno == EINTR)
      continue;

    if (rc < 0) {
      error = "Connection error: " + std::string(strerror(errno));
      break;
    }

    if (!rc) {
      if (time(nullptr) - last > 30)
        error = "Upload stalled";
      else if (!item_exists(job->id))
        error = "Upload stopped";

      continue;
    }

    size_t want =
        (size_t)std::min<uint64_t>(buffer.size(), job->size - received);
    ssize_t n = recv(job->fd, buffer.data(), want, 0);

    if (n < 0 && errno == EINTR)
      continue;

    if (n <= 0) {
      error = "Upload interrupted";
      break;
    }

    if (!store(buffer.data(), (size_t)n))
      break;

    received += (uint64_t)n;
    last = time(nullptr);

    if (received >= next_report) {
      if (!item_exists(job->id)) {
        error = "Upload stopped";
        break;
      }

      set_sent(job->id, received);
      next_report = received + report_every;
    }
  }

  set_sent(job->id, received);

  if (out >= 0 && close(out) && error.empty())
    error = "Cannot finish the package file: " + std::string(strerror(errno));

  if (error.empty() && rename(part.c_str(), job->path.c_str()))
    error = "Cannot store the package: " + std::string(strerror(errno));

  if (error.empty()) {
    set_state(job->id, QState::Waiting);
    hen_log(PASS, "[PKG] Uploaded %s (%llu bytes)", job->path.c_str(),
            (unsigned long long)received);
  } else {
    unlink(part.c_str());
    set_state(job->id, QState::Error, error);
    hen_log(ERROR, "[PKG] Upload of %s failed: %s", job->path.c_str(),
            error.c_str());
  }

  http_send(job->fd, 200, "application/json", state_json());
  close(job->fd);
  --upload_threads;

  return nullptr;
}

static bool start_upload(int c, Request &rq) {
  const std::string name = upload_name(query_param(rq.query, "name"));

  if (name.empty()) {
    http_error(c, 400, "Expected ?name= with a file name ending in .pkg");
    return false;
  }

  if (!rq.length) {
    http_error(c, 400, "Expected the package as the request body");
    return false;
  }

  const std::string full = std::string(PKGS_DIR) + name;

  {
    MtxGuard lk(g_mtx);

    for (auto it = g_queue.begin(); it != g_queue.end();) {
      if (it->target != full) {
        ++it;
        continue;
      }

      if (!finished_state(it->state)) {
        http_error(c, 400,
                   name + " is still in the queue; wait for it to finish");
        return false;
      }

      it = g_queue.erase(it);
    }
  }

  if (rq.body.size() > rq.length)
    rq.body.resize(rq.length);

  int id = add_item(name, full, QState::Uploading, true, full, rq.length);
  auto *job = new UploadJob{c, id, full, std::move(rq.body), rq.length};

  pthread_t thread;

  ++upload_threads;

  if (pthread_create(&thread, nullptr, upload_thread, job)) {
    --upload_threads;
    hen_log(ERROR, "[PKG] Could not start the upload thread for %s",
            full.c_str());
    delete job;
    set_state(id, QState::Error, "Upload failed");
    http_error(c, 400, "Cannot start the upload");

    return false;
  }

  pthread_detach(thread);

  return true;
}

static bool handle_http(int c, Request &rq) {
  if (rq.method == "GET" && rq.path == "/") {
    http_send(c, 200, "text/html; charset=utf-8",
              std::string(_binary_index_html_start,
                          _binary_index_html_end - _binary_index_html_start));
    return false;
  }

  if (rq.path == "/state") {
    http_send(c, 200, "application/json", state_json());
    return false;
  }

  if (!rq.origin.empty() && rq.origin != "http://" + rq.host) {
    hen_log(WARN, "[PKG] Rejected %s %s from origin %s (host %s)",
            rq.method.c_str(), rq.path.c_str(), rq.origin.c_str(),
            rq.host.c_str());
    http_error(c, 403, "Cross-origin request rejected");
    return false;
  }

  if (rq.method != "POST") {
    http_error(c, 405, "This request must be a POST");
    return false;
  }

  const int id = atoi(query_param(rq.query, "id").c_str());

  if (rq.path == "/clear") {
    clear_finished();
  } else if (rq.path == "/toggle-delete") {
    toggle_config("pkg.delete_after");
  } else if (rq.path == "/remove") {
    remove_item(id);
  } else if (rq.path == "/retry") {
    retry_item(id);
  } else if (rq.path == "/pause") {
    pause_item(id);
  } else if (rq.path == "/resume") {
    resume_item(id);
  } else if (rq.path == "/cancel") {
    cancel_item(id);
  } else if (rq.method == "POST" && rq.path == "/add") {
    read_body(c, rq, 8192);

    std::string message;

    if (!install_pkg(trim_text(rq.body), nullptr, &message)) {
      http_error(c, 400, message);
      return false;
    }
  } else if (rq.method == "POST" && rq.path == "/upload") {
    return start_upload(c, rq);
  } else if (rq.method == "POST" && rq.path == "/api/install") {
    read_body(c, rq, 8192);

    std::string target = json_string_after(rq.body, "target");

    if (target.empty())
      target = json_string_after(rq.body, "packages");

    std::string message;
    bool already = false;

    if (install_pkg(target, &already, &message))
      http_send(c, 200, "application/json",
                "{\"status\":\"success\",\"message\":\"" + jesc(message) +
                    "\",\"already_queued\":" + (already ? "true" : "false") +
                    "}");
    else
      http_error(c, 400, message);

    return false;
  } else {
    http_send(c, 404, "text/plain", "not found");
    return false;
  }

  http_send(c, 200, "application/json", state_json());

  return false;
}

static void handle_conn(int c) {
  int one = 1;

#ifdef SO_NOSIGPIPE
  setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif

  setsockopt(c, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));

  int rcvbuf = 4 << 20;

  setsockopt(c, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

  timeval tv{};

  tv.tv_sec = 30;
  setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
  tv.tv_sec = 15;
  setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  std::string buf;
  char tmp[8192];
  ssize_t r = recv(c, tmp, sizeof(tmp), 0);

  if (r <= 0) {
    close(c);
    return;
  }

  buf.append(tmp, (size_t)r);

  if (!starts_with_method(buf)) {
    handle_pkg_handoff(c, buf);
    close(c);
    return;
  }

  while (buf.find("\r\n\r\n") == std::string::npos) {
    r = recv(c, tmp, sizeof(tmp), 0);

    if (r <= 0) {
      close(c);
      return;
    }

    buf.append(tmp, (size_t)r);

    if (buf.size() > 65536)
      break;
  }

  size_t he = buf.find("\r\n\r\n");

  if (he == std::string::npos) {
    http_send(c, 400, "text/plain", "bad request");
    close(c);
    return;
  }

  std::string headers = buf.substr(0, he);

  size_t sp1 = headers.find(' ');
  size_t sp2 =
      sp1 == std::string::npos ? std::string::npos : headers.find(' ', sp1 + 1);

  if (sp1 == std::string::npos || sp2 == std::string::npos) {
    http_send(c, 400, "text/plain", "bad request");
    close(c);
    return;
  }

  Request rq;

  rq.method = headers.substr(0, sp1);
  rq.path = headers.substr(sp1 + 1, sp2 - sp1 - 1);

  size_t q = rq.path.find('?');

  if (q != std::string::npos) {
    rq.query = rq.path.substr(q + 1);
    rq.path.resize(q);
  }

  rq.origin = header_value(headers, "origin");
  rq.host = header_value(headers, "host");
  rq.length =
      strtoull(header_value(headers, "content-length").c_str(), nullptr, 10);
  rq.body = buf.substr(he + 4);

  if (!handle_http(c, rq))
    close(c);
}

static pthread_t worker, listener;
static bool worker_started = false, listener_started = false;

static void *listener_thread(void *) {
  bool complained = false;

  while (!stopping) {
    int s = listen_on(INADDR_ANY, server_port, 8);

    if (s < 0) {
      if (!complained) {
        hen_log(ERROR, "[PKG] Cannot listen on %u: %s; retrying", server_port,
                strerror(errno));
        complained = true;
      }

      sleep(1);
      continue;
    }

    complained = false;
    hen_log(PASS, "[PKG] Listening on port %u", server_port);

    unsigned failures = 0;

    while (!stopping) {
      pollfd p{s, POLLIN, 0};
      int rc = poll(&p, 1, 250);

      if (rc < 0 && errno != EINTR)
        break;

      if (rc <= 0)
        continue;

      if (!(p.revents & POLLIN))
        break;

      int c = accept(s, nullptr, nullptr);

      if (c >= 0) {
        failures = 0;
        handle_conn(c);

        continue;
      }

      if (errno == EINTR || errno == ECONNABORTED)
        continue;

      if (++failures >= 3)
        break;

      usleep(100000);
    }

    close(s);

    if (!stopping) {
      hen_log(ERROR, "[PKG] The listener on %u was lost (errno %d); reopening",
              server_port, errno);
      sleep(1);
    }
  }

  return nullptr;
}

bool start_pkg_server() {
  if (!stopping)
    return true;

  mkdir(PKGS_DIR, 0777);

  stopping = false;
  start_storage_scan();
  worker_started = !pthread_create(&worker, nullptr, worker_thread, nullptr);
  listener_started =
      !pthread_create(&listener, nullptr, listener_thread, nullptr);

  if (!worker_started || !listener_started)
    hen_log(ERROR, "[PKG] Could not start the installer threads");

  return worker_started && listener_started;
}

void stop_pkg_server() {
  stopping = true;

  for (int i = 0; i < 40 && upload_threads; ++i)
    usleep(50000);

  if (listener_started)
    pthread_join(listener, nullptr);

  if (worker_started)
    pthread_join(worker, nullptr);

  listener_started = worker_started = false;

#ifdef __ORBIS__
  stop_pkg_backend();
#endif
}
