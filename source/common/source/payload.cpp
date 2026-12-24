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

#include "payload.h"
#include "config.h"
#include "globals.h"
#include "log.h"
#include "payload_internal.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

using namespace payload_detail;

bool is_elf_header(const uint8_t *data, size_t size) {
  return data && size >= 4 && !memcmp(data, "\177ELF", 4);
}

bool is_self_header(const uint8_t *data, size_t size) {
  static const uint8_t orbis[] = {0x4f, 0x15, 0x3d, 0x1d};
  static const uint8_t prospero[] = {0x54, 0x14, 0xf5, 0xee};

  return data && size >= 4 &&
         (!memcmp(data, orbis, 4) || !memcmp(data, prospero, 4));
}

bool read_payload(const char *path, std::vector<uint8_t> &data) {
  int fd = open(path, O_RDONLY);

  if (fd < 0)
    return false;

  struct stat st {};

  bool ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0;

  if (ok) {
    data.resize(st.st_size);

    ok = read_all(fd, data.data(), data.size()) == data.size();
  }

  close(fd);

  if (!ok) {
    hen_log(WARN, "[Payload] %s opened but could not be read (%lld bytes)",
            path, (long long)st.st_size);
    data.clear();
  }

  return ok;
}

static bool read_field(const uint8_t *&at, const uint8_t *end,
                       std::string_view prefix, std::string &value) {
  if ((size_t)(end - at) < prefix.size() ||
      memcmp(at, prefix.data(), prefix.size()))
    return false;

  at += prefix.size();

  const uint8_t *stop = at;

  while (stop < end && stop - at < 16 && *stop != '"' && *stop >= ' ' &&
         *stop < 0x7f)
    ++stop;

  if (stop == at || stop >= end || *stop != '"')
    return false;

  value.assign((const char *)at, stop - at);
  at = stop + 1;

  return true;
}

release_tag image_release(const uint8_t *data, size_t size) {
  static const char marker[] = "\"platform\":\"" PLATFORM_NAME "\",";
  const uint8_t *end = data ? data + size : nullptr;

  for (const uint8_t *at = data; at && at < end; ++at) {
    at = std::search(at, end, marker, marker + sizeof(marker) - 1);

    if (at == end)
      break;

    const uint8_t *field = at + sizeof(marker) - 1;
    release_tag tag;
    std::string build;

    if (!read_field(field, end, "\"version\":\"", tag.version) ||
        !read_field(field, end, ",\"build\":\"", build) || build.size() > 9 ||
        build.find_first_not_of("0123456789") != std::string::npos)
      continue;

    tag.build = atoi(build.c_str());

    return tag;
  }

  return {};
}

release_tag running_release() { return {version_name, atoi(build_number)}; }

static std::vector<int> version_numbers(const std::string &version) {
  std::vector<int> numbers;

  for (size_t i = 0; i < version.size();) {
    if (!isdigit((unsigned char)version[i])) {
      ++i;
      continue;
    }

    int number = 0;

    while (i < version.size() && isdigit((unsigned char)version[i]))
      number = number * 10 + (version[i++] - '0');

    numbers.push_back(number);
  }

  return numbers;
}

int compare_release(const release_tag &left, const release_tag &right) {
  std::vector<int> a = version_numbers(left.version);
  std::vector<int> b = version_numbers(right.version);
  size_t parts = std::max(a.size(), b.size());

  a.resize(parts);
  b.resize(parts);

  if (a != b)
    return a < b ? -1 : 1;

  return (left.build > right.build) - (left.build < right.build);
}

std::string release_text(const release_tag &tag) {
  return tag.version + " build " + std::to_string(tag.build);
}

bool relay_elf(const uint8_t *data, size_t size) {
  if (!data || !size ||
      (!elf_valid(data, size) && !is_self_header(data, size))) {
    hen_log(WARN,
            "[Relay] Not sending %zu bytes to the loader: not a valid ELF or "
            "SELF",
            size);
    errno = ENOEXEC;
    return false;
  }

  int fd = connect_local(ELFLDR_PORT, 10);

  if (fd < 0) {
    LOG_PERROR("connect elfldr 9021");
    return false;
  }

  bool sent = send_all(fd, data, size);
  int saved = errno;

  shutdown(fd, SHUT_WR);
  close(fd);
  errno = saved;

  if (!sent)
    hen_log(WARN, "[Relay] Could not send %zu bytes to 127.0.0.1:9021", size);

  return sent;
}

namespace payload_detail {

bool autoload_option(const std::string &options) {
  bool autoload = false;
  size_t at = 0;

  while (at < options.size()) {
    size_t sep = options.find_first_of("&;", at);

    if (sep == std::string::npos)
      sep = options.size();

    std::string option = options.substr(at, sep - at);

    at = sep + 1;

    std::string name = option;
    std::string value;

    size_t eq = option.find('=');

    if (eq != std::string::npos) {
      name = option.substr(0, eq);
      value = option.substr(eq + 1);
    }

    if (lower_text(name) == "autoload") {
      value = lower_text(value);
      autoload = value.empty() || value == "1" || value == "true" ||
                 value == "yes" || value == "on" || value == "enable" ||
                 value == "enabled";
    }
  }

  return autoload;
}

}

static payload_entry *find_entry(std::vector<payload_entry> &entries,
                                 const std::string &name) {
  for (payload_entry &entry : entries)
    if (entry.name == name)
      return &entry;

  return nullptr;
}

bool entry_auto(const std::vector<payload_entry> &entries,
                const std::string &name) {
  for (const payload_entry &entry : entries)
    if (entry.name == name)
      return entry.autoload;

  return false;
}

static bool save_payloads(const std::vector<payload_entry> &entries) {
  std::string text =
      template_text(_binary_payloads_ini_start, _binary_payloads_ini_end);

  for (const payload_entry &entry : entries)
    text += entry.name + (entry.autoload ? "?autoload" : "") + "\n";

  return write_asset(PAYLOADS_INI, (const uint8_t *)text.data(), text.size());
}

void init_payload_ini() {
  if (!path_exists(PAYLOADS_INI))
    save_payloads({});
}

std::vector<payload_entry> payload_entries() {
  init_payload_ini();

  std::vector<payload_entry> entries;
  const std::string text = read_text_file(PAYLOADS_INI);
  size_t start = text.starts_with("\xEF\xBB\xBF") ? 3 : 0;

  while (start <= text.size()) {
    size_t end = text.find('\n', start);

    if (end == std::string::npos)
      end = text.size();

    std::string line = ini_line(text.substr(start, end - start));

    start = end + 1;

    if (line.empty())
      continue;

    bool autoload = false;
    size_t query = line.find('?');

    if (query != std::string::npos) {
      autoload = autoload_option(line.substr(query + 1));
      line.erase(query);
    }

    line = ini_line(line);

    if (line.empty())
      continue;

    if (payload_entry *known = find_entry(entries, line))
      known->autoload = known->autoload || autoload;
    else
      entries.push_back({line, autoload});
  }

  return entries;
}

bool save_order(const std::vector<std::string> &names) {
  std::vector<payload_entry> current = payload_entries();
  std::vector<payload_entry> ordered;

  for (const std::string &name : names) {
    if (find_entry(ordered, name))
      continue;

    ordered.push_back({name, entry_auto(current, name)});
  }

  for (const payload_entry &entry : current)
    if (entry.autoload && !find_entry(ordered, entry.name))
      ordered.push_back(entry);

  return save_payloads(ordered);
}

bool payload_auto(const std::string &name) {
  return entry_auto(payload_entries(), name);
}

bool set_payload_auto(const std::string &name, bool enabled) {
  std::vector<payload_entry> entries = payload_entries();

  if (payload_entry *known = find_entry(entries, name))
    known->autoload = enabled;
  else
    entries.push_back({name, enabled});

  return save_payloads(entries);
}

std::vector<std::string> sort_payloads(std::vector<std::string> names) {
  std::vector<std::string> ordered;

  std::sort(names.begin(), names.end());

  for (const payload_entry &entry : payload_entries()) {
    auto found = std::find(names.begin(), names.end(), entry.name);

    if (found == names.end())
      continue;

    ordered.push_back(*found);
    names.erase(found);
  }

  for (const std::string &rest : names)
    ordered.push_back(rest);

  return ordered;
}
