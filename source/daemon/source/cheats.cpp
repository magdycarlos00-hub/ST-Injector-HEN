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
#include "json.h"

using json = nlohmann::json;

#include "globals.h"
#include "log.h"
#include "process.h"
#include "sdk_defs.h"
#include "shellui.h"
#include "system.h"
#include "system_includes.h"

#include "xml.h"

#include <pthread.h>

#define PS2_MARKER "libScePs2EmuMenuDialog.sprx"
#define CHEAT_PAGE_SIZE 0x4000

struct cheat_patch {
  uint64_t offset = 0;
  int section = 0;
  bool absolute = false;
  bool relocated = false;
  std::vector<uint8_t> on;
  std::vector<uint8_t> off;
};

struct cheat_entry {
  std::string name;
  std::string description;
  std::string module;
  std::string file;
  bool enabled = false;
  std::vector<cheat_patch> patches;
};

struct cheat_file {
  std::string game;
  std::string process;
  std::vector<std::string> authors;
  std::vector<cheat_entry> entries;
  int master = -1;
};

static const struct {
  const char *name;
  const char *repo;
  const char *folder;
} cheat_repos[] = {
    {"etaHEN", "etaHEN/PS5_Cheats", ""},
    {"GoldHEN", "GoldHEN/GoldHEN_Cheat_Repository", ""},
    {"OnionHEN", "TeeKay87/HEN-Cheats-Collection", "cheats/"},
};

static_assert(std::size(cheat_repos) == SHELLUI_CHEAT_SOURCES,
              "Cheat sources must match the toolbox list");

static const struct {
  const char *index;
  const char *directory;
} cheat_indexes[] = {
    {"json.txt", "json"},
    {"mc4.txt", "mc4"},
    {"shn.txt", "shn"},
};

static std::atomic<bool> download_running{false};
static int download_source = 0;
static bool download_everything = false;
static std::string download_title;

static std::mutex cheat_lock;
static cheat_file loaded_cheats;
static std::string loaded_tid;
static std::string loaded_process;
static std::string loaded_version;
static unsigned skipped_files = 0;

static std::string running_title() { return front_app().tid; }

static bool no_game(const std::string &tid) {
  return tid.empty() || tid == SHELLUI_TID;
}

#ifdef __PROSPERO__

static void unlock_code(pid_t pid, uintptr_t addr, size_t size) {
  kernel_mprotect(pid, addr, size, PROT_READ | PROT_WRITE | PROT_EXEC);
}

static void relock_code(pid_t pid, uintptr_t addr, size_t size) {
  kernel_mprotect(pid, addr, size, PROT_READ | PROT_EXEC);
}

static void make_executable(pid_t pid, uintptr_t addr, size_t size) {
  unlock_code(pid, addr, size);
}

static std::string json_text(const std::string &text) { return text; }

#endif

#ifdef __ORBIS__

extern "C" {
#include "ptrace.h"
}

static void unlock_code(pid_t, uintptr_t, size_t) {}

static void relock_code(pid_t, uintptr_t, size_t) {}

static void make_executable(pid_t pid, uintptr_t addr, size_t size) {
  pt_mprotect(pid, addr, size, PROT_READ | PROT_WRITE | PROT_EXEC);
}

static std::string json_text(const std::string &text) {
  std::string out;

  out.reserve(text.size());

  bool quoted = false;

  for (size_t i = 0; i < text.size();) {
    char c = text[i];

    if (quoted) {
      out += c;

      if (c == '\\' && i + 1 < text.size()) {
        out += text[i + 1];
        i += 2;
        continue;
      }

      if (c == '"')
        quoted = false;

      ++i;
      continue;
    }

    if (c == '"') {
      quoted = true;
      out += c;
      ++i;
      continue;
    }

    if (c != '-' && (c < '0' || c > '9')) {
      out += c;
      ++i;
      continue;
    }

    if (c == '-') {
      out += c;
      ++i;
    }

    size_t digits = 0;

    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
      if (digits < 18)
        out += text[i];

      ++digits;
      ++i;
    }

    if (!digits)
      out += '0';

    if (i < text.size() && text[i] == '.') {
      ++i;

      while (i < text.size() && text[i] >= '0' && text[i] <= '9')
        ++i;
    }

    if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
      ++i;

      if (i < text.size() && (text[i] == '+' || text[i] == '-'))
        ++i;

      while (i < text.size() && text[i] >= '0' && text[i] <= '9')
        ++i;
    }
  }

  return out;
}

#endif

static std::vector<uint8_t> unhexlify(const std::string &text) {
  std::vector<uint8_t> out;
  int high = -1;

  for (char c : text) {
    int value;

    if (c >= '0' && c <= '9')
      value = c - '0';
    else if (c >= 'a' && c <= 'f')
      value = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F')
      value = c - 'A' + 10;
    else
      continue;

    if (high < 0) {
      high = value;
      continue;
    }

    out.push_back(static_cast<uint8_t>((high << 4) | value));
    high = -1;
  }

  return out;
}

static std::string field(const json &node, const char *key) {
  if (!node.contains(key))
    return "";

  const json &value = node[key];

  if (value.is_string())
    return value.get<std::string>();

  if (value.is_number_integer())
    return std::to_string(value.get<int64_t>());

  return "";
}

static bool parse_json_cheat(const std::string &text, cheat_file &out) {
  json root = json::parse(json_text(text), nullptr, false);

  if (root.is_discarded()) {
    hen_log(FAIL, "[Cheats] Bad JSON in cheat file");
    return false;
  }

  if (!root.is_object() || !root.contains("process") || !root.contains("name"))
    return false;

  std::string process = field(root, "process");

  if (out.process.empty())
    out.process = process;

  if (out.game.empty())
    out.game = field(root, "name");

  if (root.contains("credits")) {
    for (const auto &author : root["credits"])
      if (author.is_string())
        out.authors.push_back(author.get<std::string>());
  }

  if (!root.contains("mods"))
    return true;

  for (const auto &mod : root["mods"]) {
    if (!mod.is_object() || !mod.contains("name"))
      continue;

    cheat_entry entry;

    entry.name = field(mod, "name");
    entry.description = field(mod, "description");
    entry.module = process;

    if (!mod.contains("memory"))
      continue;

    for (const auto &memory : mod["memory"]) {
      if (!memory.is_object())
        continue;

      std::string offset = field(memory, "offset");
      std::string on = field(memory, "on");
      std::string off = field(memory, "off");
      std::string section = field(memory, "section");

      if (offset.empty() || on.empty() || off.empty())
        continue;

      cheat_patch patch;

      patch.offset = strtoull(offset.c_str(), nullptr, 16);
      patch.on = unhexlify(on);
      patch.off = unhexlify(off);

      if (!section.empty())
        patch.section = atoi(section.c_str());

      entry.patches.push_back(std::move(patch));
    }

    if (!entry.patches.empty())
      out.entries.push_back(std::move(entry));
  }

  return true;
}

static bool parse_xml_cheat(const std::string &text, cheat_file &out) {
  XMLDocument doc;

  if (doc.Parse(text.c_str(), text.size()) != XML_SUCCESS)
    return false;

  XMLElement *trainer = doc.FirstChildElement("Trainer");

  if (!trainer)
    return false;

  const char *process = trainer->Attribute("Process");
  const char *game = trainer->Attribute("Game");
  const char *author = trainer->Attribute("Moder");

  if (out.process.empty() && process)
    out.process = process;

  if (out.game.empty() && game)
    out.game = game;

  if (author && *author)
    out.authors.push_back(author);

  for (XMLElement *node = trainer->FirstChildElement("Cheat"); node;
       node = node->NextSiblingElement("Cheat")) {
    cheat_entry entry;
    const char *title = node->Attribute("Text");
    const char *description = node->Attribute("Description");

    entry.name = title ? title : "";
    entry.description = description ? description : "";
    entry.module = out.process;

    for (XMLElement *line = node->FirstChildElement("Cheatline"); line;
         line = line->NextSiblingElement("Cheatline")) {
      const char *offset = line->FirstChildElement("Offset")
                               ? line->FirstChildElement("Offset")->GetText()
                               : nullptr;
      const char *on = line->FirstChildElement("ValueOn")
                           ? line->FirstChildElement("ValueOn")->GetText()
                           : nullptr;
      const char *off = line->FirstChildElement("ValueOff")
                            ? line->FirstChildElement("ValueOff")->GetText()
                            : nullptr;
      const char *section = line->FirstChildElement("Section")
                                ? line->FirstChildElement("Section")->GetText()
                                : nullptr;

      if (!offset || !on || !off)
        continue;

      cheat_patch patch;

      patch.offset = strtoull(offset, nullptr, 16);
      patch.on = unhexlify(on);
      patch.off = unhexlify(off);
      patch.absolute = line->FirstChildElement("Absolute") != nullptr;

      if (section)
        patch.section = atoi(section);

      if (!patch.on.empty() && !patch.off.empty())
        entry.patches.push_back(std::move(patch));
    }

    if (!entry.name.empty() && !entry.patches.empty())
      out.entries.push_back(std::move(entry));
  }

  return true;
}

static bool parse_mc4_cheat(const std::string &text, cheat_file &out) {
  size_t size = 0;
  uint8_t *plain = mc4_decrypt(reinterpret_cast<const uint8_t *>(text.data()),
                               text.size(), &size);

  if (!plain)
    return false;

  std::string xml(reinterpret_cast<char *>(plain), size);

  free(plain);

  return parse_xml_cheat(xml, out);
}

static bool matches_title(const std::string &name, const std::string &tid) {
  return !tid.empty() && name.starts_with(tid);
}

static bool console_cheat(const std::string &name) {
#ifdef __ORBIS__
  return !name.starts_with("PPSA");
#else
  return !name.empty();
#endif
}

static std::vector<int> version_parts(const std::string &text) {
  std::vector<int> parts;
  int value = -1;

  for (char c : text) {
    if (c >= '0' && c <= '9') {
      value = (value < 0 ? 0 : value) * 10 + (c - '0');
      continue;
    }

    if (value >= 0)
      parts.push_back(value);

    value = -1;

    if (c != '.')
      return parts;
  }

  if (value >= 0)
    parts.push_back(value);

  return parts;
}

static std::string installed_version(const std::string &tid,
                                     const char *base = "") {
  std::string meta =
      "/system_data/priv/appmeta/" + std::string(base) + tid + "/";
  std::string sfo = read_text_file(meta + "param.sfo");

  std::string app = sfo_text(sfo, "APP_VER");
  std::string master = sfo_text(sfo, "VERSION");

  if (!app.empty() || !master.empty())
    return version_parts(app) < version_parts(master) ? master : app;

  std::string json = read_text_file(meta + "param.json");
  size_t at = json.find("\"contentVersion\"");
  size_t open = at == std::string::npos ? at : json.find('"', at + 16);
  size_t close = open == std::string::npos ? open : json.find('"', open + 1);

  return close == std::string::npos ? ""
                                    : json.substr(open + 1, close - open - 1);
}

std::string title_versions() {
  json versions = json::object();

  for (const char *base : {"external/", ""}) {
    std::vector<std::string> titles;

    list_dir(std::string("/system_data/priv/appmeta/") + base, titles);

    for (const std::string &title : titles) {
      if (title.size() != 9)
        continue;

      std::string found = installed_version(title, base);

      if (!found.empty())
        versions[title] = found;
    }
  }

  return versions.dump(-1, ' ', true);
}

static bool usable_version(const std::string &name, const std::string &tid,
                           const std::vector<int> &installed) {
  if (installed.empty() || name.size() <= tid.size() + 1)
    return true;

  std::vector<int> made_for = version_parts(name.substr(tid.size() + 1));

  return made_for.empty() || made_for == installed;
}

static std::string cheat_executable(const std::string &name,
                                    const std::string &tid) {
  size_t at = tid.size() + 1;

  while (at < name.size() &&
         ((name[at] >= '0' && name[at] <= '9') || name[at] == '.'))
    at++;

  if (at >= name.size() || name[at] != '_')
    return "";

  std::string rest = name.substr(at + 1);

  for (const char *kind : {".elf", ".bin", ".self"}) {
    size_t end = rest.find(kind);

    if (end != std::string::npos)
      return rest.substr(0, end + strlen(kind));
  }

  return "";
}

static std::string declared_process(const std::string &text,
                                    const std::string &ext) {
  bool json = ext == "json";
  const char *key = json ? "\"process\"" : "Process=\"";
  size_t at = text.find(key);

  if (at == std::string::npos)
    return "";

  size_t open = json ? text.find('"', at + strlen(key)) : at + strlen(key) - 1;

  if (open == std::string::npos)
    return "";

  size_t close = text.find('"', open + 1);

  return close == std::string::npos ? ""
                                    : text.substr(open + 1, close - open - 1);
}

static bool usable_executable(const std::string &name, const std::string &tid,
                              const std::string &text, const std::string &ext,
                              const std::string &running, bool &specific) {
  std::string made_for = cheat_executable(name, tid);

  specific = !made_for.empty();

  if (!specific) {
    made_for = declared_process(text, ext);
    specific =
        !made_for.empty() && strcasecmp(made_for.c_str(), "eboot.bin") != 0;
  }

  return !specific || running.empty() ||
         strcasecmp(made_for.c_str(), running.c_str()) == 0;
}

static constexpr const char *cheat_folders[] = {
    CHEATS_DIRECTORY, "/data/GoldHEN/cheats/", "/data/GoldHEN/cheats/json/",
    "/data/GoldHEN/cheats/shn/", "/data/GoldHEN/cheats/mc4/"};

int reload_cheats() {
  std::lock_guard<std::mutex> guard(cheat_lock);

  process_info app = front_app();

  loaded_cheats = cheat_file();
  loaded_tid = no_game(app.tid) ? "" : app.tid;
  loaded_process = loaded_tid.empty() ? "" : app.name;

  if (loaded_tid.empty())
    return 0;

  std::map<std::string, std::string> paths;

  for (const char *folder : cheat_folders) {
    std::vector<std::string> listed;

    if (!list_dir(folder, listed))
      continue;

    for (const std::string &name : listed)
      paths.emplace(name, std::string(folder) + name);
  }

  if (paths.empty()) {
    hen_log(WARN, "[Cheats] No cheat files in %s or /data/GoldHEN/cheats",
            CHEATS_DIRECTORY);
    return 0;
  }

  std::string version = installed_version(loaded_tid);
  std::vector<int> installed = version_parts(version);
  std::vector<std::string> files;
  unsigned other_versions = 0;
  unsigned other_executables = 0;
  unsigned used = 0;

  for (const auto &[name, path] : paths) {
    if (!matches_title(name, loaded_tid))
      continue;

    if (usable_version(name, loaded_tid, installed))
      files.push_back(name);
    else
      other_versions++;
  }

  std::sort(files.begin(), files.end());

  struct candidate {
    std::string name;
    std::string text;
    std::string ext;
    bool specific;
  };

  std::vector<candidate> usable;

  for (const std::string &name : files) {
    std::string text = read_text_file(paths[name]);

    if (text.empty()) {
      hen_log(WARN, "[Cheats] %s is empty or unreadable", name.c_str());
      continue;
    }

    size_t dot = name.rfind('.');
    std::string ext = dot == std::string::npos ? "" : name.substr(dot + 1);
    bool specific = false;

    if (ext != "json" && ext != "mc4" && ext != "shn" && ext != "xml")
      continue;

    if (!usable_executable(name, loaded_tid, text, ext, loaded_process,
                           specific)) {
      other_executables++;
      continue;
    }

    usable.push_back({name, std::move(text), ext, specific});
  }

  std::stable_sort(usable.begin(), usable.end(),
                   [](const candidate &a, const candidate &b) {
                     return a.specific && !b.specific;
                   });

  for (const candidate &file : usable) {
    size_t before = loaded_cheats.entries.size();
    bool ok = false;

    loaded_cheats.process.clear();
    used++;

    if (file.ext == "json")
      ok = parse_json_cheat(file.text, loaded_cheats);
    else if (file.ext == "mc4")
      ok = parse_mc4_cheat(file.text, loaded_cheats);
    else
      ok = parse_xml_cheat(file.text, loaded_cheats);

    if (!ok)
      hen_log(ERROR, "[Cheats] Could not parse %s", file.name.c_str());

    for (size_t i = before; i < loaded_cheats.entries.size(); ++i)
      loaded_cheats.entries[i].file = file.name;
  }

  hen_log(PASS,
          "[Cheats] Loaded %lu cheats for %s %s (%s) from %lu file(s); left "
          "out %u for other versions, %u for other executables",
          (unsigned long)loaded_cheats.entries.size(), loaded_tid.c_str(),
          version.empty() ? "version unknown" : version.c_str(),
          loaded_process.c_str(), (unsigned long)used, other_versions,
          other_executables);

  loaded_version = version;
  skipped_files = other_versions;

  return (int)loaded_cheats.entries.size();
}

static std::string target_tid;
static pid_t target_pid = -1;
static bool target_ps2 = false;
static uintptr_t target_base = 0;

#ifdef __PROSPERO__

struct proc_vm_map_entry {
  uintptr_t start;
  uintptr_t end;
  uintptr_t size;
  uintptr_t offset;
  uint32_t prot;
  char name[32];
};

struct proc_vm_maps {
  std::vector<proc_vm_map_entry> entries;
};

static proc_vm_maps vm_maps(pid_t pid) {
  uintptr_t proc = 0;

  kernel_copyout(KERNEL_ADDRESS_ALLPROC, &proc, sizeof(proc));

  if (!proc)
    return {};

  while (proc) {
    int cur_pid = 0;

    kernel_copyout(proc + KERNEL_OFFSET_PROC_P_PID, &cur_pid, sizeof(cur_pid));

    if (cur_pid == pid)
      break;

    uintptr_t next_proc = 0;

    kernel_copyout(proc, &next_proc, sizeof(next_proc));
    proc = next_proc;
  }

  if (!proc) {
    hen_log(WARN, "[Cheats] PID %d is not in the kernel process list",
            (int)pid);
    return {};
  }

  uintptr_t vmspace = 0;

  kernel_copyout(proc + PROC_VMSPACE_OFFSET, &vmspace, sizeof(vmspace));

  if (!vmspace)
    return {};

  uintptr_t entry = 0;

  kernel_copyout(vmspace + VMSPACE_ROOT_ENTRY, &entry, sizeof(entry));

  uint32_t num_entries = 0;

  kernel_copyout(vmspace + VMSPACE_NUM_ENTRIES, &num_entries,
                 sizeof(num_entries));

  if (!num_entries || !entry)
    return {};

  proc_vm_maps maps;

  maps.entries.reserve(num_entries);

  for (uint32_t i = 0; i < num_entries && entry; i++) {
    proc_vm_map_entry map_entry{};

    kernel_copyout(entry + VMSPACE_ENTRY_START, &map_entry.start,
                   sizeof(map_entry.start));
    kernel_copyout(entry + VMSPACE_ENTRY_END, &map_entry.end,
                   sizeof(map_entry.end));
    kernel_copyout(entry + VMSPACE_ENTRY_OFFSET, &map_entry.offset,
                   sizeof(map_entry.offset));

    map_entry.size = map_entry.end - map_entry.start;

    uint16_t prot = 0;

    kernel_copyout(entry + VMSPACE_ENTRY_PROT, &prot, sizeof(prot));
    map_entry.prot = prot & VMSPACE_PROT_MASK;

    char namebuf[32] = {0};

    kernel_copyout(entry + VMSPACE_ENTRY_NAME, namebuf, sizeof(namebuf));

    bool valid = false;

    for (int j = 0; j < 32 && namebuf[j] != '\0'; j++) {
      if (namebuf[j] >= 32 && namebuf[j] <= 126) {
        valid = true;
        break;
      }
    }

    if (valid) {
      std::strncpy(map_entry.name, namebuf, sizeof(map_entry.name) - 1);
    } else {
      snprintf(map_entry.name, sizeof(map_entry.name), "(NoName)%u", i);
    }

    maps.entries.push_back(map_entry);

    uintptr_t next_entry = 0;

    kernel_copyout(entry + 0x08, &next_entry, sizeof(next_entry));

    if (next_entry == 0 || next_entry == entry)
      break;

    entry = next_entry;
  }

  return maps;
}

static proc_vm_maps target_maps;

#endif

static uintptr_t dynlib_base(const std::string &module) {
  if (target_pid <= 0)
    return 0;

  uint32_t handle = 0;

  if (!module.empty() && module != "eboot.bin" &&
      kernel_dynlib_handle(target_pid, module.c_str(), &handle) != 0)
    handle = 0;

  intptr_t base = kernel_dynlib_mapbase_addr(target_pid, handle);

  return base > 0 ? (uintptr_t)base : 0;
}

static bool refresh_target(const std::string &tid) {
  if (tid == target_tid && target_pid > 0 && kill(target_pid, 0) == 0)
    return true;

  target_tid.clear();
  target_ps2 = false;
  target_base = 0;

  const process_info running = front_app();

  target_pid = running.tid == tid ? running.process_id : -1;

#ifdef __PROSPERO__
  target_maps.entries.clear();
#endif

  if (target_pid <= 0)
    return false;

#ifdef __PROSPERO__
  target_maps = vm_maps(target_pid);

  for (const auto &entry : target_maps.entries)
    if (strstr(entry.name, PS2_MARKER)) {
      target_ps2 = true;
      break;
    }
#endif

#ifdef __ORBIS__
  uint32_t marker = 0;

  target_ps2 = kernel_dynlib_handle(target_pid, PS2_MARKER, &marker) == 0;
#endif

  target_tid = tid;
  target_base = dynlib_base("");
  hen_log(INFO, "[Cheats] Target is %s (PID %d), base 0x%lx%s", tid.c_str(),
          (int)target_pid, (unsigned long)target_base,
          target_ps2 ? ", ps2" : "");

  return true;
}

static uintptr_t module_base(const std::string &module) {
  if (uintptr_t base = dynlib_base(module))
    return base;

#ifdef __PROSPERO__
  for (const auto &entry : target_maps.entries) {
    if (!(entry.prot & PROT_EXEC))
      continue;

    if (module.empty() || strstr(entry.name, module.c_str()))
      return entry.start;
  }

  for (const auto &entry : target_maps.entries)
    if ((entry.prot & PROT_EXEC) && strstr(entry.name, "executable"))
      return entry.start;

  return target_maps.entries.empty() ? 0 : target_maps.entries.front().start;
#endif

#ifdef __ORBIS__
  return target_base;
#endif
}

enum patch_result { PATCH_DONE, PATCH_UNVERIFIED, PATCH_FAILED };

static patch_result write_patch(pid_t pid, uintptr_t addr,
                                const std::vector<uint8_t> &bytes,
                                bool verify) {
  unlock_code(pid, addr, bytes.size());

  patch_result result = PATCH_FAILED;

  if (pt_copyin(pid, bytes.data(), addr, bytes.size()) == 0) {
    result = PATCH_DONE;

    if (verify) {
      std::vector<uint8_t> seen(bytes.size(), 0);

      if (pt_copyout(pid, addr, seen.data(), seen.size()) != 0 || seen != bytes)
        result = PATCH_UNVERIFIED;
    }
  }

  relock_code(pid, addr, bytes.size());

  return result;
}

static bool make_code_cave(pid_t pid, uintptr_t addr, size_t size) {
  uintptr_t page = addr & ~(uintptr_t)(CHEAT_PAGE_SIZE - 1);
  size_t span = (size + CHEAT_PAGE_SIZE - 1) & ~(size_t)(CHEAT_PAGE_SIZE - 1);

  intptr_t mem = pt_mmap(pid, page, span, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

  if (mem == -1) {
    hen_log(ERROR, "[Cheats] Could not back the code cave at 0x%lx",
            (unsigned long)page);
    return false;
  }

  make_executable(pid, mem, span);

  return true;
}

static void fix_master_dependent(pid_t pid, uintptr_t base, cheat_entry &entry,
                                 size_t index) {
  if (loaded_cheats.master < 0 || (int)index == loaded_cheats.master)
    return;

  if (entry.name.find("MC") == std::string::npos || entry.patches.size() != 1 ||
      entry.patches[0].section == 0)
    return;

  cheat_entry &master = loaded_cheats.entries[loaded_cheats.master];

  if (master.patches.empty())
    return;

  cheat_patch &anchor = master.patches[0];
  cheat_patch &patch = entry.patches[0];

  uintptr_t at = anchor.absolute ? anchor.offset : base + anchor.offset;
  std::vector<uint8_t> window(anchor.on.size(), 0);

  unlock_code(pid, at, window.size());
  pt_copyout(pid, at, window.data(), window.size());
  relock_code(pid, at, window.size());

  auto found = std::search(window.begin(), window.end(), patch.off.begin(),
                           patch.off.end());

  if (found != window.end())
    patch.offset = anchor.offset + std::distance(window.begin(), found);
  else
    patch.offset = ((anchor.offset >> 8) << 8) | (patch.offset & 0xFF);
}

bool toggle_cheat(size_t index) {
  std::lock_guard<std::mutex> guard(cheat_lock);

  if (index >= loaded_cheats.entries.size()) {
    hen_log(WARN, "[Cheats] Cheat index %lu is out of range; %lu loaded",
            (unsigned long)index, (unsigned long)loaded_cheats.entries.size());
    return false;
  }

  std::string tid = running_title();

  if (no_game(tid)) {
    hen_log(WARN, "[Cheats] No running game to patch");
    return false;
  }

#ifdef __ORBIS__
  refresh_target(tid);
#endif

  if (tid != target_tid || target_pid <= 0 || kill(target_pid, 0) != 0) {
    hen_log(WARN, "[Cheats] %s is not mapped yet", tid.c_str());
    notify("Is still reading %s, try again in a moment", tid.c_str());
    return false;
  }

  pid_t pid = target_pid;
  cheat_entry &entry = loaded_cheats.entries[index];

  if (loaded_cheats.master < 0 &&
      (entry.name.find("Master Code") != std::string::npos ||
       entry.name.find("Mastercode") != std::string::npos))
    loaded_cheats.master = (int)index;

  if (pt_attach(pid) < 0) {
    hen_log(ERROR, "[Cheats] Could not attach to %d", pid);
    return false;
  }

  uintptr_t base = module_base(entry.module);
  bool ps2 = target_ps2;
  bool enable = !entry.enabled;
  bool ok = true;

  if (!base && !ps2) {
    for (const cheat_patch &patch : entry.patches) {
      if (patch.absolute)
        continue;

      hen_log(FAIL, "[Cheats] No module base for %s, refusing to patch %s",
              entry.module.empty() ? "the executable" : entry.module.c_str(),
              entry.name.c_str());
      notify("Could not locate %s in memory", tid.c_str());
      pt_detach(pid, 0);

      return false;
    }
  }

  fix_master_dependent(pid, base, entry, index);

  for (cheat_patch &patch : entry.patches) {
    uintptr_t addr =
        (ps2 || patch.absolute) ? patch.offset : base + patch.offset;
    const std::vector<uint8_t> &bytes = enable ? patch.on : patch.off;

    patch_result result = write_patch(pid, addr, bytes, enable);

    if (result == PATCH_DONE)
      continue;

    if (result == PATCH_UNVERIFIED && !patch.relocated &&
        make_code_cave(pid, addr, bytes.size()) &&
        write_patch(pid, addr, bytes, true) == PATCH_DONE) {
      patch.relocated = true;
      continue;
    }

    hen_log(FAIL, "[Cheats] %s did not take at 0x%lx", entry.name.c_str(),
            (unsigned long)addr);
    ok = false;
    break;
  }

  pt_detach(pid, 0);

  if (ok) {
    entry.enabled = enable;
    hen_log(INFO, "[Cheats] %s switched %s in PID %d", entry.name.c_str(),
            enable ? "on" : "off", (int)pid);
  }

  if (!ok)
    hen_log(FAIL, "[Cheats] %s failed (base 0x%lx%s)", entry.name.c_str(),
            (unsigned long)base, ps2 ? ", ps2" : "");

  return ok;
}

static std::string list_loaded() {
  std::string out;

  for (size_t i = 0; i < loaded_cheats.entries.size(); ++i) {
    const cheat_entry &entry = loaded_cheats.entries[i];

    out += std::to_string(i);
    out += '\t';
    out += entry.enabled ? '1' : '0';
    out += '\t';
    out += entry.name;
    out += '\t';
    out += entry.description;
    out += '\t';
    out += entry.file;
    out += '\n';
  }

  return out;
}

void warm_cheats(const std::string &tid) {
  if (no_game(tid))
    return;

  bool stale = false;
  std::string process = front_app().name;

  {
    std::lock_guard<std::mutex> guard(cheat_lock);

    stale = tid != loaded_tid || process != loaded_process;
  }

  if (stale)
    reload_cheats();

  std::lock_guard<std::mutex> guard(cheat_lock);

  refresh_target(tid);
}

std::string cheat_list_status() {
  process_info app = front_app();
  std::string tid = no_game(app.tid) ? "" : app.tid;

  {
    std::lock_guard<std::mutex> guard(cheat_lock);

    if (tid == loaded_tid && (tid.empty() || app.name == loaded_process))
      return list_loaded();
  }

  reload_cheats();

  std::lock_guard<std::mutex> guard(cheat_lock);

  return list_loaded();
}

static int fetch_from(const std::string &raw, const std::string &tid,
                      bool everything) {
  Downloader downloader;
  int taken = 0;
  int reached = 0;
  int misses = 0;

  for (const auto &source : cheat_indexes) {
    std::string text;

    if (!downloader.fetch_text((raw + source.index).c_str(), text)) {
      hen_log(ERROR, "[Cheats] Could not fetch %s", source.index);
      continue;
    }

    reached++;

    for (size_t pos = 0; pos < text.size();) {
      size_t nl = text.find('\n', pos);
      std::string line = text.substr(
          pos, nl == std::string::npos ? std::string::npos : nl - pos);

      pos = nl == std::string::npos ? text.size() : nl + 1;

      size_t split = line.find('=');
      std::string name =
          split == std::string::npos ? line : line.substr(0, split);

      while (!name.empty() && (name.back() == '\r' || name.back() == ' '))
        name.pop_back();

      if (!console_cheat(name) || name.find('/') != std::string::npos)
        continue;

      if (everything
              ? file_extension(name) != std::string(".") + source.directory
              : !matches_title(name, tid))
        continue;

      std::string url = raw + source.directory + "/" + name;
      std::string target = std::string(CHEATS_DIRECTORY) + name;

      if (downloader.fetch(url.c_str(), target.c_str())) {
        misses = 0;
        ++taken;
      } else if (++misses >= 20) {
        hen_log(ERROR, "[Cheats] Giving up after %d failures in a row", misses);
        return taken;
      }
    }
  }

  return reached ? taken : -1;
}

static int fetch_cheats(const char *repo, const char *folder,
                        const std::string &tid, bool everything) {
  const std::string hosts[] = {
      std::string("https://raw.githubusercontent.com/") + repo + "/HEAD/" +
          folder,
      std::string("https://cdn.jsdelivr.net/gh/") + repo + "@HEAD/" + folder,
  };

  for (const std::string &host : hosts) {
    int taken = fetch_from(host, tid, everything);

    if (taken >= 0)
      return taken;

    hen_log(ERROR, "[Cheats] %s could not be reached", host.c_str());
  }

  return -1;
}

static void *cheat_download_thread(void *) {
  int source = download_source;
  bool everything = download_everything;
  const char *name = cheat_repos[source].name;
  std::string tid = download_title.empty() ? running_title() : download_title;

  if (everything) {
    tid = "every title";
    notify("Is downloading every %s cheat; this takes a few "
           "minutes",
           name);
  } else if (no_game(tid)) {
    hen_log(WARN, "[Cheats] Download from %s needs a running game", name);
    notify("Needs a game running to find its cheats");
    download_running = false;
    return nullptr;
  }

  mkdir(HEN_DIRECTORY "cheats", 0777);

  int taken = fetch_cheats(cheat_repos[source].repo, cheat_repos[source].folder,
                           tid, everything);

  if (taken > 0) {
    int usable = reload_cheats();

    std::lock_guard<std::mutex> guard(cheat_lock);

    if (!everything && tid == loaded_tid && !usable && skipped_files)
      notify("Found cheats for %s, but none for version %s", tid.c_str(),
             loaded_version.c_str());
    else
      notify("Downloaded %d cheat file(s) for %s", taken, tid.c_str());
  } else if (taken < 0) {
    notify("Could not reach %s for cheats; check the "
           "network",
           name);
  } else {
    notify("Found no %s cheats for %s", name, tid.c_str());
  }

  hen_log(INFO, "[Cheats] Fetched %d file(s) for %s from %s", taken,
          tid.c_str(), name);

  download_running = false;

  return nullptr;
}

bool download_cheats(int source, const std::string &title_id, bool everything) {
  if (source < 0 || source >= (int)std::size(cheat_repos))
    return false;

  if (download_running.exchange(true))
    return true;

  download_source = source;
  download_title = title_id;
  download_everything = everything;

  pthread_t thread;

  if (pthread_create(&thread, nullptr, cheat_download_thread, nullptr) != 0) {
    hen_log(ERROR, "[Cheats] Could not start the download thread");
    download_running = false;
    return false;
  }

  pthread_detach(thread);

  return true;
}
