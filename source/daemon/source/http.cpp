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

#include "globals.h"
#include "log.h"
#include "payload.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"

#include "daemon.h"

DECLARE_ASSET(ca_roots_pem)

#define DOWNLOAD_LIMIT (64u * 1024u * 1024u)
#define UPDATE_CHECK_BYTES (128u * 1024u)
#define UPDATE_CHECK_ATTEMPTS 6
#define UPDATE_CHECK_DELAY 20

struct download_sink {
  int file;
  std::string *text;
  size_t total;
  bool failed;
  size_t limit;
};

static size_t on_download_data(char *data, size_t size, size_t count,
                               void *user) {
  download_sink *sink = static_cast<download_sink *>(user);
  size_t bytes = size * count;

  if (sink->total + bytes > DOWNLOAD_LIMIT) {
    hen_log(ERROR, "[HTTP] Download is larger than the %u byte limit",
            (unsigned)DOWNLOAD_LIMIT);
    sink->failed = true;
    return 0;
  }

  if (sink->text) {
    sink->text->append(data, bytes);
    sink->total += bytes;

    return bytes;
  }

  if (!write_all(sink->file, data, bytes)) {
    hen_log(ERROR, "[HTTP] Download write failed after %zu bytes: errno=%d",
            sink->total, errno);
    sink->failed = true;
    return 0;
  }

  sink->total += bytes;

  return bytes;
}

static std::mutex download_lock;

struct sce_http_api {
  int context = -1;

  sceNetInitFn net_init = nullptr;
  sceNetPoolCreateFn net_pool_create = nullptr;
  sceSslInitFn ssl_init = nullptr;
  sceHttpInitFn http_init = nullptr;
  sceHttpCreateTemplateFn create_template = nullptr;
  sceHttpDeleteTemplateFn delete_template = nullptr;
  sceHttpCreateConnectionWithURLFn create_connection = nullptr;
  sceHttpDeleteConnectionFn delete_connection = nullptr;
  sceHttpCreateRequestWithURLFn create_request = nullptr;
  sceHttpDeleteRequestFn delete_request = nullptr;
  sceHttpSendRequestFn send_request = nullptr;
  sceHttpGetStatusCodeFn status_code = nullptr;
  sceHttpReadDataFn read_data = nullptr;
  sceHttpGetAllResponseHeadersFn all_headers = nullptr;
  sceHttpParseResponseHeaderFn parse_header = nullptr;
  sceHttpSetAutoRedirectFn auto_redirect = nullptr;
  sceHttpsSetSslCallbackFn ssl_callback = nullptr;
  sceHttpSetResponseHeaderMaxSizeFn header_max = nullptr;
  sceHttpSetResolveTimeOutFn resolve_timeout = nullptr;
  sceHttpSetConnectTimeOutFn connect_timeout = nullptr;
  sceHttpSetSendTimeOutFn send_timeout = nullptr;
  sceHttpSetRecvTimeOutFn recv_timeout = nullptr;
  sceHttpsLoadCertFn load_cert = nullptr;
};

static std::vector<std::string> pem_entries(const char *pem, size_t size) {
  static const char begin[] = "-----BEGIN CERTIFICATE-----";
  static const char end[] = "-----END CERTIFICATE-----";

  std::vector<std::string> entries;
  std::string_view text(pem, size);
  size_t position = 0;

  while ((position = text.find(begin, position)) != std::string_view::npos) {
    size_t stop = text.find(end, position);

    if (stop == std::string_view::npos)
      break;

    stop += sizeof(end) - 1;

    if (stop < text.size() && text[stop] == '\n')
      ++stop;

    entries.emplace_back(text.substr(position, stop - position));
    position = stop;
  }

  return entries;
}

static void trust_bundle(const sce_http_api &api) {
  static std::vector<std::string> certificates;
  static std::vector<SceSslData> data;
  static std::vector<const SceSslData *> list;

  if (!api.load_cert)
    return;

  certificates =
      pem_entries((const char *)ca_roots_pem_start, ca_roots_pem_size);

  for (auto &pem : certificates) {
    data.push_back({pem.data(), pem.size()});
  }

  for (const SceSslData &entry : data)
    list.push_back(&entry);

  int rc = api.load_cert(api.context, (int)list.size(), list.data(), nullptr,
                         nullptr);

  if (rc < 0)
    hen_log(WARN, "[HTTP] Loading %zu trusted roots failed (0x%x)", list.size(),
            (unsigned)rc);
}

static int accept_certificate() { return 0; }

static const sce_http_api *sce_http_client() {
  static sce_http_api api;
  static bool attempted = false;
  static bool ready = false;

  if (attempted)
    return ready ? &api : nullptr;

  attempted = true;

  static const struct {
    uint32_t id;
    const char *name;
  } modules[] = {
      {0x8000001c, "libSceNet.sprx"},
      {0x80000009, "libSceNetCtl.sprx"},
      {0x8000000b, "libSceSsl.sprx"},
      {0x8000000a, "libSceHttp.sprx"},
  };

  int handles[4] = {-1, -1, -1, -1};

  for (unsigned i = 0; i < 4; ++i) {
    uint32_t handle = 0;
    int rc = sceSysmoduleLoadModuleInternal(modules[i].id);

    if (rc)
      hen_log(WARN, "[HTTP] sysmodule 0x%x did not load (0x%x)", modules[i].id,
              (unsigned)rc);

    if (!kernel_dynlib_handle(getpid(), modules[i].name, &handle))
      handles[i] = (int)handle;

    hen_log(DEBUG, "[HTTP] sysmodule 0x%x loaded; %s handle %d", modules[i].id,
            modules[i].name, handles[i]);
  }

  int net = handles[0];
  int ssl = handles[2];
  int http = handles[3];

  if (!resolve_sdk_function(net, "sceNetInit", api.net_init, "HTTP") ||
      !resolve_sdk_function(net, "sceNetPoolCreate", api.net_pool_create, "HTTP") ||
      !resolve_sdk_function(ssl, "sceSslInit", api.ssl_init, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpInit", api.http_init, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpCreateTemplate", api.create_template, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpDeleteTemplate", api.delete_template, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpCreateConnectionWithURL", api.create_connection, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpDeleteConnection", api.delete_connection, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpCreateRequestWithURL", api.create_request, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpDeleteRequest", api.delete_request, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpSendRequest", api.send_request, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpGetStatusCode", api.status_code, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpReadData", api.read_data, "HTTP"))
    return nullptr;

  if (!resolve_sdk_function(http, "sceHttpGetAllResponseHeaders",
                            api.all_headers, "HTTP") ||
      !resolve_sdk_function(http, "sceHttpParseResponseHeader",
                            api.parse_header, "HTTP"))
    api.all_headers = nullptr;

  resolve_sdk_function(http, "sceHttpSetAutoRedirect", api.auto_redirect);
  resolve_sdk_function(http, "sceHttpsSetSslCallback", api.ssl_callback);
  resolve_sdk_function(http, "sceHttpSetResponseHeaderMaxSize", api.header_max);
  resolve_sdk_function(http, "sceHttpSetResolveTimeOut", api.resolve_timeout);
  resolve_sdk_function(http, "sceHttpSetConnectTimeOut", api.connect_timeout);
  resolve_sdk_function(http, "sceHttpSetSendTimeOut", api.send_timeout);
  resolve_sdk_function(http, "sceHttpSetRecvTimeOut", api.recv_timeout);
  resolve_sdk_function(http, "sceHttpsLoadCert", api.load_cert);

  api.net_init();

  int pool = api.net_pool_create(NAME, SCE_NET_POOL_SIZE, 0);

  if (pool < 0) {
    hen_log(ERROR, "[HTTP] sceNetPoolCreate failed (0x%x)", (unsigned)pool);
    return nullptr;
  }

  int tls = api.ssl_init(SCE_SSL_POOL_SIZE);

  if (tls < 0) {
    hen_log(ERROR, "[HTTP] sceSslInit failed (0x%x)", (unsigned)tls);
    return nullptr;
  }

  api.context = api.http_init(pool, tls, SCE_HTTP_POOL_SIZE);

  if (api.context < 0) {
    hen_log(ERROR, "[HTTP] sceHttpInit failed (0x%x)", (unsigned)api.context);
    return nullptr;
  }

  trust_bundle(api);

  ready = true;

  return &api;
}

static std::string redirect_target(const std::string &from,
                                   const std::string &location) {
  if (location.starts_with("http://") || location.starts_with("https://"))
    return location;

  size_t scheme = from.find("://");

  if (scheme == std::string::npos)
    return location;

  size_t host_end = from.find('/', scheme + 3);
  std::string origin =
      host_end == std::string::npos ? from : from.substr(0, host_end);

  if (location.starts_with("/"))
    return origin + location;

  return origin + "/" + location;
}

static bool run_sce_download(const sce_http_api *api, const char *source,
                             download_sink &sink,
                             std::string *reached = nullptr) {
  std::string url = source;

  for (int hop = 0; hop <= SCE_HTTP_MAX_REDIRECTS; ++hop) {
    int tmpl =
        api->create_template(api->context, NAME, SCE_HTTP_VERSION_1_1, 1);
    int connection = -1;
    int request = -1;
    int status = 0;
    int result = tmpl;
    std::string next;
    bool done = false;

    if (tmpl >= 0) {
      if (api->auto_redirect)
        api->auto_redirect(tmpl, api->all_headers ? 0 : 1);

      if (api->header_max)
        api->header_max(tmpl, SCE_HTTP_HEADER_MAX);

      if (api->ssl_callback)
        api->ssl_callback(tmpl, reinterpret_cast<void *>(&accept_certificate),
                          nullptr);

      connection = api->create_connection(tmpl, url.c_str(), 0);
      result = connection;
    }

    if (connection >= 0) {
      request = api->create_request(
          connection, reached ? SCE_HTTP_METHOD_HEAD : SCE_HTTP_METHOD_GET,
          url.c_str(), 0);
      result = request;
    }

    if (request >= 0) {
      if (api->resolve_timeout)
        api->resolve_timeout(request, SCE_HTTP_TIMEOUT_RESOLVE);

      if (api->connect_timeout)
        api->connect_timeout(request, SCE_HTTP_TIMEOUT_CONNECT);

      if (api->send_timeout)
        api->send_timeout(request, SCE_HTTP_TIMEOUT_IO);

      if (api->recv_timeout)
        api->recv_timeout(request, SCE_HTTP_TIMEOUT_IO);

      result = api->send_request(request, nullptr, 0);
    }

    if (request >= 0 && result >= 0) {
      result = api->status_code(request, &status);

      if (result >= 0 && status >= 300 && status < 400) {
        char *headers = nullptr;
        size_t size = 0;
        const char *value = nullptr;
        size_t length = 0;

        if (api->all_headers &&
            api->all_headers(request, &headers, &size) >= 0 && headers &&
            api->parse_header(headers, size, "Location", &value, &length) >=
                0 &&
            value && length)
          next =
              redirect_target(url, std::string(value, strnlen(value, length)));
        else
          status = -1;
      } else if (result >= 0 && reached) {
        *reached = url;
        done = true;
      } else if (result >= 0 && status == 200) {
        char buffer[0x4000];
        int count;

        while ((count = api->read_data(request, buffer, sizeof(buffer))) > 0) {
          if (on_download_data(buffer, 1, (size_t)count, &sink) !=
              (size_t)count) {
            result = -1;
            break;
          }

          if (sink.limit && sink.total >= sink.limit) {
            count = 0;
            break;
          }
        }

        if (count < 0)
          result = count;

        done = result >= 0;
      }
    }

    if (request >= 0)
      api->delete_request(request);

    if (connection >= 0)
      api->delete_connection(connection);

    if (tmpl >= 0)
      api->delete_template(tmpl);

    if (done && (reached || sink.total))
      return true;

    if (!next.empty() && result >= 0) {
      url = next;
      continue;
    }

    hen_log(ERROR, "[HTTP] %s failed (status %d, code 0x%x)", url.c_str(),
            status, (unsigned)result);

    return false;
  }

  hen_log(ERROR, "[HTTP] %s redirected too many times", source);

  return false;
}
static bool perform_download(const char *url, download_sink &sink) {
  const sce_http_api *api = sce_http_client();

  return api && run_sce_download(api, url, sink);
}

bool Downloader::fetch(const char *url, const char *path, bool quiet) {
  std::lock_guard<std::mutex> guard(download_lock);

  int file = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0777);

  if (file < 0) {
    hen_log(ERROR, "[HTTP] Could not open %s", path);
    return false;
  }

  download_sink sink{file, nullptr, 0, false, 0};
  bool ok = perform_download(url, sink);

  close(file);

  if (!ok) {
    remove(path);
    return false;
  }

  return true;
}

bool Downloader::fetch_text(const char *url, std::string &text, size_t limit) {
  std::lock_guard<std::mutex> guard(download_lock);

  text.clear();

  download_sink sink{-1, &text, 0, false, limit};

  if (perform_download(url, sink))
    return true;

  text.clear();

  return false;
}

std::string package_url(const std::string &url) {
  std::string reached;

  {
    std::lock_guard<std::mutex> guard(download_lock);
    const sce_http_api *api = sce_http_client();
    download_sink sink{-1, nullptr, 0, false, 0};

    if (!api || !run_sce_download(api, url.c_str(), sink, &reached))
      reached.clear();
  }

  if (reached.empty())
    reached = url;
  else if (reached != url)
    hen_log(INFO, "[PKG] %s redirects to %s", url.c_str(), reached.c_str());

  if (reached.size() < 4 ||
      strcasecmp(reached.c_str() + reached.size() - 4, ".pkg"))
    reached += reached.find('?') == std::string::npos ? "?.pkg" : "&.pkg";

  return reached;
}

static bool download_to(const char *url, const char *path) {
  Downloader downloader;

  return downloader.fetch(url, path, false);
}

static std::atomic<bool> update_running{false};
static std::string update_source;

static void *update_thread(void *) {
  std::string url = update_source;
  std::string message;

  hen_log(INFO, "[Update] Downloading %s", url.c_str());
  notify("Downloading the latest " NAME_SYM "...");

  if (!download_to(url.c_str(), UPDATE_FILE ".tmp")) {
    notify("The update download failed");
  } else if (!apply_update(UPDATE_FILE ".tmp", message)) {
    hen_log(INFO, "[Update] %s", message.c_str());
    notify("%s", message.c_str());
    remove(UPDATE_FILE ".tmp");
  }

  update_running = false;

  return nullptr;
}

bool start_update(const std::string &url, std::string &message) {
  if (!url.empty() && !url.starts_with("http://") &&
      !url.starts_with("https://")) {
    message = "Expected an http or https link";
    return false;
  }

  if (update_running.exchange(true)) {
    message = "An update is already running";
    return false;
  }

  update_source = url.empty() ? UPDATE_URL : url;

  pthread_t thread;

  if (pthread_create(&thread, nullptr, update_thread, nullptr) != 0) {
    update_running = false;
    hen_log(ERROR, "[Update] Could not start the update thread");
    message = "Could not start the update thread";

    return false;
  }

  pthread_detach(thread);
  message = "Downloading " + update_source;

  return true;
}

static void *update_check_thread(void *) {
  std::string head;
  Downloader downloader;
  bool fetched = false;

  for (int attempt = 0; attempt < UPDATE_CHECK_ATTEMPTS && !fetched;
       ++attempt) {
    if (attempt)
      sleep(UPDATE_CHECK_DELAY);

    fetched = downloader.fetch_text(UPDATE_URL, head, UPDATE_CHECK_BYTES);
  }

  if (!fetched) {
    hen_log(WARN, "[Update] Could not check for a newer release");
    return nullptr;
  }

  const release_tag latest = image_release(
      reinterpret_cast<const uint8_t *>(head.data()), head.size());
  const release_tag running = running_release();

  if (latest.build < 0) {
    hen_log(WARN, "[Update] The latest release has no " PLATFORM_NAME " tag");
    return nullptr;
  }

  if (compare_release(latest, running) <= 0) {
    hen_log(INFO, "[Update] Up to date (%s, latest %s)",
            release_text(running).c_str(), release_text(latest).c_str());
    return nullptr;
  }

  hen_log(PASS, "[Update] %s is available, running %s",
          release_text(latest).c_str(), release_text(running).c_str());
  notify(NAME_SYM " %s is available. Update it from the toolbox",
         release_text(latest).c_str());

  return nullptr;
}

void start_update_check() {
  if (!access(UPDATE_CHECKED_MARKER, F_OK) ||
      !touch_file(UPDATE_CHECKED_MARKER))
    return;

  spawn_thread(update_check_thread);
}
