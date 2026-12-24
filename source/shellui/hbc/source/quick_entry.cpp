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
#include "system_includes.h"

#include "defs.h"
#include "hbc.h"
#include "nav_patch.h"
#include "utilities.h"

#ifdef __PROSPERO__
using namespace hbc;

namespace {
constexpr unsigned char kOpNewArray = 0x07;
constexpr unsigned char kOpPutOwnByIndex = 0x42;
constexpr unsigned char kOpPutOwnByIndexL = 0x43;
constexpr unsigned char kOpCall4 = 0x53;
constexpr unsigned char kOpLoadParam = 0x6a;
constexpr unsigned char kOpLoadConstUInt8 = 0x6c;
constexpr unsigned char kOpLoadConstNull = 0x75;
constexpr unsigned char kOpSwitchImm = 0x83;
constexpr unsigned char kOpJumpFirst = 0x8c;
constexpr unsigned char kOpJumpLast = 0xbd;
constexpr unsigned char kOpJmpFalse = 0x90;
constexpr unsigned char kOpJStrictEqual = 0xba;

constexpr unsigned char kOpFrameCalls[] = {0x4d, 0x4e, 0x50, 0x54,
                                           0x55, 0x56, 0x57, 0x58};

constexpr unsigned char kOpLength[256] = {
    1, 10, 14, 2, 3, 8, 10, 4, 3, 9, 3, 3, 3, 3, 4, 4,  4,  4, 4,  4, 4, 4, 4,
    4, 4,  4,  4, 4, 4, 4,  4, 4, 4, 4, 4, 4, 4, 3, 3,  4,  4, 3,  4, 5, 4, 5,
    4, 5,  2,  2, 2, 5, 5,  6, 8, 6, 8, 6, 8, 6, 8, 4,  5,  7, 5,  7, 4, 7, 5,
    5, 7,  4,  4, 4, 6, 5,  6, 4, 4, 4, 5, 5, 6, 7, 7,  7,  7, 4,  7, 3, 2, 2,
    3, 2,  3,  1, 1, 3, 5,  7, 5, 7, 5, 7, 4, 4, 3, 6,  3,  6, 10, 4, 6, 4, 6,
    2, 2,  2,  2, 2, 2, 3,  2, 3, 3, 3, 3, 4, 3, 2, 14, 18, 1, 3,  1, 5, 7, 3,
    4, 3,  2,  5, 3, 6, 3,  6, 3, 6, 2, 5, 4, 7, 4, 7,  4,  7, 4,  7, 4, 7, 4,
    7, 4,  7,  4, 7, 4, 7,  4, 7, 4, 7, 4, 7, 4, 7, 4,  7,  4, 7,  4, 7, 4, 7,
    4, 7,  4,  7, 4, 7, 4,  4, 4, 4, 4, 4, 4, 4, 4, 4,  4,  4, 4,  4,
};

constexpr uint32_t kHbcKnownVersion = 89;
constexpr size_t kHbcVersionOffset = 8;
constexpr size_t kHbcBigIntCountOffset = 64;
constexpr size_t kHbcBigIntStorageOffset = 68;
constexpr size_t kHbcRegExpCountOffset = 72;
constexpr size_t kHbcRegExpStorageOffset = 76;
constexpr size_t kHbcValueBufferSizeOffset = 88;
constexpr size_t kHbcModuleCountOffset = 96;
constexpr size_t kHbcSourceCountOffset = 100;
constexpr size_t kHbcSourceEntrySize = 8;

constexpr unsigned char kHbcFlagExceptions = 0x08;
constexpr unsigned char kHbcFlagDebugInfo = 0x10;
constexpr unsigned char kHbcFlagOverflowed = 0x20;

constexpr size_t kQeCallArea = 10;
constexpr size_t kQeBuilderRegs = 14;
constexpr size_t kQeMapperRegs = 4;
constexpr size_t kQeSmallCallArea = 8;
constexpr size_t kQeEnvSlots = 3;
constexpr size_t kQeFrameMax = 127;

constexpr std::string_view kQeTitle = HOMEUI_NAV_TITLE;
constexpr std::string_view kQeControlId = QUICK_MENU_ID;

struct QeItem {
  std::string_view label;
  std::string_view link;
  std::string_view icon;
};

constexpr QeItem kQeItems[] = {
    {"Toolbox", HOMEUI_NAV_URI_PREFIX "1", HOMEUI_NAV_ICON},
    {"Payloads", HOMEUI_NAV_URI_PREFIX "payloads",
     HOMEUI_NAV_ICON_DIR HOMEUI_NAV_ITEM_ICON_1},
    {"Plugins", HOMEUI_NAV_URI_PREFIX "plugins",
     HOMEUI_NAV_ICON_DIR HOMEUI_NAV_ITEM_ICON_2},
    {"Cheats", HOMEUI_NAV_URI_PREFIX "cheats",
     HOMEUI_NAV_ICON_DIR HOMEUI_NAV_ITEM_ICON_3},
    {"Package Installer", HOMEUI_NAV_URI_PREFIX "pkg",
     HOMEUI_NAV_ICON_DIR HOMEUI_NAV_ITEM_ICON_4},
    {"Configuration", HOMEUI_NAV_URI_PREFIX "config",
     HOMEUI_NAV_ICON_DIR HOMEUI_NAV_ITEM_ICON_5},
};

constexpr std::string_view kQeDonors[] = {
    "FCGL:FunctionControlGamingLounge messagesAccessorInitialize error",
    "FCGL:FunctionControlGamingLounge messagesAccessorTerminate error",
    "FCGL:FunctionControlGamingLounge messagesAccessorFinalize error",
    "FCGL:FunctionControlGamingLounge discordAccessorTerminate error",
    "FCGL:FunctionControlGamingLounge discordAccessorInitialize error",
    "FCGL:FunctionControlGamingLounge discordAccessorFinalize error",
    "FCGL:FunctionControlGamingLounge getAccountId error",
    "FCGL:FunctionControlBar fetchDiscordAvailabilityInfo error",
    "FCGL:FunctionControlBar messagesAccessorInitialize error",
    "FCGL:FunctionControlBar discordAccessorInitialize error",
    "FCGL:FunctionControlBar discordAccessorTerminate error",
    "FCGL:FunctionControlBar messagesAccessorFinalize error",
    "FCGL:FunctionControlBar updateTotalItemCount error",
    "FCGL:FunctionControlBar messagesAccessorGetNewArrivalFlag error",
    "FCGL:FunctionControlBar User.setInfo ccGameBaseFCDiscordTooltipHint "
    "error",
    "FCGL:FunctionControlBar User.setInfo ccGameBaseFCDiscord error",
    "FCGL:FunctionControlBar getCommunicationRestrictionStatusWithReason "
    "error",
    "FCGL:FunctionControlBar User.getInfo error",
    "function-control-gaming-lounge-not-signed-in-header",
    "function-control-gaming-lounge-offline-header",
    "function-control-gaming-lounge-loading-indicator",
    "purgedCsusRestrictedStatusCache",
    "msgid_sign_up_psn_groups",
    "msgid_sr_updates",
};

struct QeFunction {
  size_t header;
  size_t offset;
  size_t size;
  unsigned char flags;
  unsigned char frame;
  unsigned char env;
};

struct QeIns {
  size_t at;
  size_t size;
  unsigned char op;
};

struct QeModule {
  uint32_t number;
  uint32_t factory;
};

struct QeImport {
  uint32_t module;
  bool interop;
};

struct QeDonor {
  size_t length;
  size_t offset;
  uint32_t id;
};

struct QeText {
  std::string_view text;
  std::vector<unsigned char> bytes;
  size_t units;
  uint32_t id;
};

struct QeEdit {
  size_t offset;
  std::vector<unsigned char> bytes;
};

using QeCode = std::vector<unsigned char>;

bool qe_skip(const char *why) {
  hen_log(WARN, "[QuickMenu] Own entry skipped: %s", why);
  return false;
}

size_t qe_align(size_t at) { return (at + 3) & ~(size_t)3; }

bool qe_function(const HermesImage &img, uint32_t id, QeFunction *out) {
  if (id >= img.functions)
    return false;

  size_t at =
      img.function_headers + static_cast<size_t>(id) * kHbcFunctionHeaderSize;

  if (at + kHbcFunctionHeaderSize > img.size)
    return false;

  out->header = at;
  out->flags = img.data[at + 15];
  out->env = img.data[at + 12];
  out->frame = (unsigned char)(read_u32le(img.data + at + 8) >> 25);
  out->offset = read_u32le(img.data + at) & 0x1FFFFFF;
  out->size = read_u32le(img.data + at + 4) & 0x7FFF;

  if (out->flags & kHbcFlagOverflowed) {
    size_t large = ((size_t)(read_u32le(img.data + at + 8) & 0x1FFFFFF) << 16) |
                   out->offset;

    if (large + 12 > img.size)
      return false;

    out->offset = read_u32le(img.data + large);
    out->size = read_u32le(img.data + large + 8);
  }

  return out->offset <= img.size && out->size <= img.size - out->offset;
}

bool qe_plain_function(const HermesImage &img, uint32_t id, QeFunction *out) {
  return qe_function(img, id, out) &&
         !(out->flags &
           (kHbcFlagExceptions | kHbcFlagDebugInfo | kHbcFlagOverflowed));
}

bool qe_decode(const unsigned char *body, size_t size,
               std::vector<QeIns> *out) {
  out->clear();

  for (size_t at = 0; at < size;) {
    size_t len = kOpLength[body[at]];

    if (!len || len > size - at)
      return false;

    out->push_back({at, len, body[at]});
    at += len;
  }

  return true;
}

bool qe_decode(const HermesImage &img, const QeFunction &fn,
               std::vector<QeIns> *out) {
  return qe_decode(img.data + fn.offset, fn.size, out);
}

bool qe_function_at(const HermesImage &img, size_t addr, uint32_t *id) {
  for (uint32_t i = 0; i < img.functions; ++i) {
    QeFunction fn = {};

    if (!qe_function(img, i, &fn) || (fn.flags & kHbcFlagOverflowed))
      continue;

    if (addr < fn.offset || addr >= fn.offset + fn.size)
      continue;

    *id = i;

    return true;
  }

  return false;
}

bool qe_module_table(const HermesImage &img, std::vector<QeModule> *out) {
  QeFunction global = {};

  if (!qe_function(img, 0, &global))
    return false;

  const unsigned char *body = img.data + global.offset;

  for (size_t at = 0; at + 9 <= global.size;) {
    if (body[at] == kOpCreateClosure) {
      uint32_t factory = read_u16le(body + at + 3);
      size_t next = at + 5;

      if (body[next] == kOpPutOwnByIndex && body[next + 2] == body[at + 1]) {
        out->push_back({body[next + 3], factory});
        at = next + 4;
        continue;
      }

      if (body[next] == kOpPutOwnByIndexL && body[next + 2] == body[at + 1] &&
          next + 7 <= global.size) {
        out->push_back({read_u32le(body + next + 3), factory});
        at = next + 7;
        continue;
      }
    }

    ++at;
  }

  return !out->empty();
}

bool qe_module_factory(const std::vector<QeModule> &table, uint32_t number,
                       uint32_t *factory) {
  for (size_t i = table.size(); i-- > 0;) {
    if (table[i].number != number)
      continue;

    *factory = table[i].factory;

    return true;
  }

  return false;
}

bool qe_factory_module(const std::vector<QeModule> &table, uint32_t factory,
                       uint32_t *number) {
  for (size_t i = table.size(); i-- > 0;) {
    if (table[i].factory != factory)
      continue;

    *number = table[i].number;

    return true;
  }

  return false;
}

bool qe_factory_of(const std::vector<uint32_t> &factories, uint32_t id,
                   uint32_t *factory) {
  bool found = false;

  for (uint32_t candidate : factories) {
    if (candidate > id)
      break;

    *factory = candidate;
    found = true;
  }

  return found;
}

uint32_t qe_tree_end(const HermesImage &img,
                     const std::vector<uint32_t> &factories, uint32_t factory) {
  for (uint32_t candidate : factories) {
    if (candidate > factory)
      return candidate;
  }

  return img.functions;
}

bool qe_get(const unsigned char *body, const QeIns &ins, unsigned char *dst,
            unsigned char *object, uint32_t *prop) {
  if (ins.op == kOpGetByIdShort)
    *prop = body[ins.at + 4];
  else if (ins.op == kOpGetById)
    *prop = read_u16le(body + ins.at + 4);
  else
    return false;

  *dst = body[ins.at + 1];
  *object = body[ins.at + 2];

  return true;
}

bool qe_only_function(const HermesImage &img, unsigned char op, size_t operand,
                      uint32_t value, uint32_t *id) {
  std::vector<QeIns> code;
  size_t hits = 0;

  for (size_t at = 0; at + operand + 2 <= img.size; ++at) {
    if (img.data[at] != op || read_u16le(img.data + at + operand) != value)
      continue;

    uint32_t owner = 0;
    QeFunction fn = {};

    if (!qe_function_at(img, at, &owner) || !qe_function(img, owner, &fn) ||
        !qe_decode(img, fn, &code))
      continue;

    bool aligned = false;

    for (const QeIns &ins : code)
      aligned = aligned || ins.at == at - fn.offset;

    if (!aligned || (hits && owner == *id))
      continue;

    *id = owner;
    ++hits;
  }

  return hits == 1;
}

bool qe_import(const HermesImage &img, uint32_t factory, unsigned char slot,
               QeImport *out) {
  QeFunction fn = {};
  std::vector<QeIns> code;

  if (!qe_function(img, factory, &fn) || !qe_decode(img, fn, &code))
    return false;

  const unsigned char *body = img.data + fn.offset;
  size_t store = 0, stores = 0;

  for (size_t i = 0; i < code.size(); ++i) {
    if (code[i].op != kOpStoreToEnvironment || body[code[i].at + 2] != slot)
      continue;

    store = i;
    ++stores;
  }

  if (stores != 1 || store < 2)
    return false;

  unsigned char reg = body[code[store].at + 3];
  size_t at = store - 1;

  auto passes = [&](size_t i) {
    const unsigned char *p = body + code[i].at;

    return code[i].op == kOpCall2 && p[1] == reg && p[4] == reg;
  };

  if (!passes(at))
    return false;

  out->interop = false;

  if (at >= 2 && code[at - 1].op == kOpCall2) {
    if (!passes(at - 1))
      return false;

    out->interop = true;
    --at;
  }

  const QeIns &load = code[at - 1];
  const unsigned char *p = body + load.at;

  if (p[1] != reg)
    return false;

  if (load.op == kOpLoadConstZero)
    out->module = 0;
  else if (load.op == kOpLoadConstUInt8)
    out->module = p[2];
  else if (load.op == kOpLoadConstInt)
    out->module = read_u32le(p + 2);
  else
    return false;

  return true;
}

bool qe_string_entry(const HermesImage &img, uint32_t id, bool *wide,
                     size_t *offset, size_t *length) {
  size_t slot = img.string_table + static_cast<size_t>(id) * 4;

  if (id >= img.strings || slot + 4 > img.size)
    return false;

  uint32_t packed = read_u32le(img.data + slot);
  size_t at = (packed >> 1) & 0x7FFFFF;
  size_t len = packed >> 24;

  if (len == 0xFF) {
    size_t entry = img.overflow_table + at * 8;

    if (entry + 8 > img.size)
      return false;

    at = read_u32le(img.data + entry);
    len = read_u32le(img.data + entry + 4);
  }

  *wide = packed & 1;
  *offset = at;
  *length = len;

  return true;
}

bool qe_free_window(const HermesImage &img, uint32_t id, size_t *offset,
                    size_t *length) {
  bool wide = false;
  size_t own = 0, len = 0;

  if (!qe_string_entry(img, id, &wide, &own, &len) || wide || !len)
    return false;

  std::vector<bool> blocked(len, false);

  for (uint32_t i = 0; i < img.strings; ++i) {
    bool other_wide = false;
    size_t other = 0, n = 0;

    if (i == id || !qe_string_entry(img, i, &other_wide, &other, &n))
      continue;

    if (other_wide)
      n *= 2;

    if (!n || other >= own + len || other + n <= own)
      continue;

    size_t lo = other > own ? other - own : 0;
    size_t hi = other + n < own + len ? other + n - own : len;

    for (size_t k = lo; k < hi; ++k)
      blocked[k] = true;
  }

  size_t run = 0;

  *length = 0;

  for (size_t k = 0; k < len; ++k) {
    run = blocked[k] ? 0 : run + 1;

    if (run > *length) {
      *offset = own + k + 1 - run;
      *length = run;
    }
  }

  return *length != 0;
}

bool qe_source_table(const HermesImage &img, size_t *offset, uint32_t *count) {
  const unsigned char *h = img.data;
  size_t at =
      qe_align(img.value_buffer + read_u32le(h + kHbcValueBufferSizeOffset));

  at = qe_align(at + (size_t)read_u32le(h + kHbcBigIntCountOffset) * 8);
  at = qe_align(at + read_u32le(h + kHbcBigIntStorageOffset));
  at = qe_align(at + (size_t)read_u32le(h + kHbcRegExpCountOffset) * 8);
  at = qe_align(at + read_u32le(h + kHbcRegExpStorageOffset));
  at = qe_align(at + (size_t)read_u32le(h + kHbcModuleCountOffset) * 8);

  *offset = at;
  *count = read_u32le(h + kHbcSourceCountOffset);

  if (!range_contains(img.size, at, (size_t)*count * kHbcSourceEntrySize))
    return false;

  for (uint32_t i = 0; i < *count; ++i) {
    const unsigned char *entry = h + at + (size_t)i * kHbcSourceEntrySize;

    if (read_u32le(entry) >= img.functions ||
        read_u32le(entry + 4) >= img.strings)
      return false;
  }

  return true;
}

void qe_op(QeCode &code, std::initializer_list<unsigned char> bytes) {
  code.insert(code.end(), bytes);
}

void qe_u16(QeCode &code, uint32_t value) {
  code.push_back((unsigned char)(value & 0xFF));
  code.push_back((unsigned char)(value >> 8));
}

void qe_number(QeCode &code, unsigned char reg, uint32_t value) {
  if (!value) {
    qe_op(code, {kOpLoadConstZero, reg});
  } else if (value <= 0xFF) {
    qe_op(code, {kOpLoadConstUInt8, reg, (unsigned char)value});
  } else {
    qe_op(code, {kOpLoadConstInt, reg});

    for (size_t k = 0; k < 4; ++k)
      code.push_back((unsigned char)(value >> (k * 8)));
  }
}

void qe_load(QeCode &code, unsigned char reg, uint32_t text) {
  qe_op(code, {kOpLoadConstString, reg});
  qe_u16(code, text);
}

void qe_read(QeCode &code, unsigned char dst, unsigned char object,
             uint32_t prop) {
  qe_op(code, {kOpGetById, dst, object, 0});
  qe_u16(code, prop);
}

void qe_put(QeCode &code, unsigned char object, unsigned char value,
            uint32_t prop) {
  if (prop <= 0xFF) {
    qe_op(code, {kOpPutNewOwnByIdShort, object, value, (unsigned char)prop});
  } else {
    qe_op(code, {kOpPutNewOwnById, object, value});
    qe_u16(code, prop);
  }
}

bool qe_has_op(const std::vector<QeIns> &code, unsigned char op) {
  for (const QeIns &ins : code) {
    if (ins.op == op)
      return true;
  }

  return false;
}

bool qe_has_frame_call(const std::vector<QeIns> &code) {
  for (unsigned char op : kOpFrameCalls) {
    if (qe_has_op(code, op))
      return true;
  }

  return false;
}

bool qe_is_jump(unsigned char op) {
  return op >= kOpJumpFirst && op <= kOpJumpLast;
}

long qe_jump_target(const unsigned char *body, const QeIns &ins) {
  if (ins.op & 1)
    return (long)ins.at + (int32_t)read_u32le(body + ins.at + 1);

  return (long)ins.at + (signed char)body[ins.at + 1];
}

QeEdit qe_header(const HermesImage &img, const QeFunction &fn, size_t offset,
                 size_t size, unsigned char frame, unsigned char env) {
  std::vector<unsigned char> head(
      img.data + fn.header, img.data + fn.header + kHbcFunctionHeaderSize);
  uint32_t words[3] = {
      (read_u32le(head.data()) & ~(uint32_t)0x1FFFFFF) | (uint32_t)offset,
      (read_u32le(head.data() + 4) & ~(uint32_t)0x7FFF) | (uint32_t)size,
      (read_u32le(head.data() + 8) & (uint32_t)0x1FFFFFF) |
          ((uint32_t)frame << 25),
  };

  for (size_t w = 0; w < 3; ++w) {
    for (size_t k = 0; k < 4; ++k)
      head[w * 4 + k] = (unsigned char)(words[w] >> (k * 8));
  }

  head[12] = env;

  return {fn.header, head};
}
}

namespace hbc {
bool patch_hbc_quick_entry(const BufferView &hbc, size_t file_length) {
  HermesImage img = {};

  if (!hermes_open(hbc, &img))
    return false;

  uint32_t seen = 0;

  if (hermes_find_string(img, kQeItems[0].link, &seen))
    return true;

  uint32_t unfiltered = 0;

  if (!hermes_find_string(img, "unfilteredFunctionControls", &unfiltered))
    return false;

  uint32_t version = read_u32le(hbc.data + kHbcVersionOffset);

  if (version != kHbcKnownVersion) {
    hen_log(WARN,
            "[QuickMenu] Own entry skipped: bytecode version %u, only %u is "
            "known",
            version, kHbcKnownVersion);
    return false;
  }

  uint32_t jsx = 0, bind = 0, def = 0, es_module = 0, list_prop = 0;
  uint32_t linking = 0, open_url = 0, id_prop = 0, label_prop = 0;
  uint32_t left_prop = 0, uri_prop = 0, press_prop = 0, title_prop = 0;
  uint32_t items_prop = 0, icon_prop = 0, visible = 0, get_menu_prop = 0;
  uint32_t component = 0, concat = 0, find = 0, controls = 0, vr_label = 0;
  uint32_t vr_icon = 0;

  if (!hermes_find_string(img, "jsx", &jsx) ||
      !hermes_find_string(img, "bind", &bind) ||
      !hermes_find_string(img, "default", &def) ||
      !hermes_find_string(img, "__esModule", &es_module) ||
      !hermes_find_string(img, "FunctionControl", &list_prop) ||
      !hermes_find_string(img, "LinkingPS", &linking) ||
      !hermes_find_string(img, "openURL", &open_url) ||
      !hermes_find_string(img, "id", &id_prop) ||
      !hermes_find_string(img, "label", &label_prop) ||
      !hermes_find_string(img, kQmLeftIconProp, &left_prop) ||
      !hermes_find_string(img, kQmUriProp, &uri_prop) ||
      !hermes_find_string(img, "onPress", &press_prop) ||
      !hermes_find_string(img, "title", &title_prop) ||
      !hermes_find_string(img, "listItems", &items_prop) ||
      !hermes_find_string(img, "icon", &icon_prop) ||
      !hermes_find_string(img, kQmVisibleProp, &visible) ||
      !hermes_find_string(img, "getMenu", &get_menu_prop) ||
      !hermes_find_string(img, "Component", &component) ||
      !hermes_find_string(img, "concat", &concat) ||
      !hermes_find_string(img, "find", &find) ||
      !hermes_find_string(img, "controls", &controls) ||
      !hermes_find_string(img, kQmControlLabel, &vr_label) ||
      !hermes_find_string(img, kQmControlIcon, &vr_icon))
    return qe_skip("a name the entry needs is not in the bundle");

  uint32_t telemetry[3] = {};
  size_t telemetry_count = 0;

  for (std::string_view name :
       {"telemetryName", "telemetryInteractCta", "locationScene"}) {
    uint32_t id = 0;

    if (hermes_find_string(img, name, &id) && id <= 0xFFFF)
      telemetry[telemetry_count++] = id;
  }

  for (uint32_t id :
       {unfiltered, jsx,      bind,          def,        es_module,
        list_prop,  linking,  open_url,      id_prop,    label_prop,
        left_prop,  uri_prop, press_prop,    title_prop, items_prop,
        icon_prop,  visible,  get_menu_prop, component,  concat,
        find,       controls, vr_label,      vr_icon}) {
    if (id > 0xFFFF)
      return qe_skip("a string id is past 16 bits");
  }

  std::vector<QeModule> table;

  if (!qe_module_table(img, &table))
    return qe_skip("no module table");

  std::vector<uint32_t> factories;

  for (const QeModule &entry : table)
    factories.push_back(entry.factory);

  std::sort(factories.begin(), factories.end());
  factories.erase(std::unique(factories.begin(), factories.end()),
                  factories.end());

  uint32_t mapper = 0, bar = 0, bar_module = 0;
  QeFunction mapper_fn = {}, bar_fn = {};
  std::vector<QeIns> mapper_code, bar_code;

  if (!qe_only_function(img, kOpPutNewOwnById, 3, unfiltered, &mapper) ||
      !qe_factory_of(factories, mapper, &bar) ||
      !qe_factory_module(table, bar, &bar_module) ||
      !qe_plain_function(img, mapper, &mapper_fn) ||
      !qe_plain_function(img, bar, &bar_fn) ||
      !qe_decode(img, mapper_fn, &mapper_code) ||
      !qe_decode(img, bar_fn, &bar_code))
    return qe_skip("no single control bar state function");

  const unsigned char *bar_body = img.data + bar_fn.offset;
  const unsigned char *mapper_body = img.data + mapper_fn.offset;
  size_t made = 0;

  for (const QeIns &ins : bar_code) {
    if (ins.op == kOpCreateClosure &&
        read_u16le(bar_body + ins.at + 3) == mapper)
      ++made;
  }

  if (made != 1)
    return qe_skip("the state function is not made by the bar module");

  uint32_t comp = 0, comp_factory = 0;
  QeFunction comp_fn = {};
  std::vector<QeIns> comp_code;

  if (!qe_only_function(img, kOpLoadConstString, 2, vr_icon, &comp) ||
      !qe_factory_of(factories, comp, &comp_factory) ||
      !qe_function(img, comp, &comp_fn) || !qe_decode(img, comp_fn, &comp_code))
    return qe_skip("no single headset control to learn from");

  const unsigned char *comp_body = img.data + comp_fn.offset;
  size_t jsx_at = 0, jsx_hits = 0, menu_at = 0, menu_hits = 0;
  bool labelled = false;

  for (size_t i = 0; i < comp_code.size(); ++i) {
    const QeIns &ins = comp_code[i];
    unsigned char dst = 0, object = 0;
    uint32_t prop = 0;

    if (ins.op == kOpLoadConstString &&
        read_u16le(comp_body + ins.at + 2) == vr_label)
      labelled = true;

    if (qe_get(comp_body, ins, &dst, &object, &prop) && prop == jsx) {
      jsx_at = i;
      ++jsx_hits;
    }

    if (ins.op == kOpPutNewOwnById &&
        read_u16le(comp_body + ins.at + 3) == get_menu_prop) {
      menu_at = i;
      ++menu_hits;
    }
  }

  if (!labelled || jsx_hits != 1 || menu_hits != 1 || jsx_at < 1 ||
      menu_at < 1 || jsx_at + 2 >= comp_code.size())
    return qe_skip("the headset control is not the shape we know");

  unsigned char dst = 0, object = 0;
  uint32_t prop = 0;

  if (comp_code[jsx_at - 1].op != kOpLoadFromEnvironment ||
      comp_code[jsx_at + 1].op != kOpLoadFromEnvironment ||
      !qe_get(comp_body, comp_code[jsx_at + 2], &dst, &object, &prop) ||
      prop != def || comp_code[menu_at - 1].op != kOpCreateClosure)
    return qe_skip("the headset control imports are not where expected");

  QeImport jsx_import = {}, button_import = {};

  if (!qe_import(img, comp_factory, comp_body[comp_code[jsx_at - 1].at + 3],
                 &jsx_import) ||
      !qe_import(img, comp_factory, comp_body[comp_code[jsx_at + 1].at + 3],
                 &button_import) ||
      jsx_import.interop)
    return qe_skip("the headset module imports are not the shape we know");

  uint32_t get_menu = read_u16le(comp_body + comp_code[menu_at - 1].at + 3);
  uint32_t menu_factory = 0;
  QeFunction get_menu_fn = {};
  std::vector<QeIns> code;
  size_t menu_loads = 0;

  if (!qe_function(img, get_menu, &get_menu_fn) ||
      !qe_decode(img, get_menu_fn, &code))
    return qe_skip("the headset menu opener is missing");

  for (const QeIns &ins : code) {
    uint32_t factory = 0;

    if (ins.op != kOpLoadConstInt ||
        !qe_module_factory(
            table, read_u32le(img.data + get_menu_fn.offset + ins.at + 2),
            &factory))
      continue;

    menu_factory = factory;
    ++menu_loads;
  }

  if (menu_loads != 1)
    return qe_skip("the headset menu opener loads no single module");

  size_t list_hits = 0;
  unsigned char list_slot = 0;

  for (uint32_t id = menu_factory;
       id < qe_tree_end(img, factories, menu_factory); ++id) {
    QeFunction fn = {};

    if (!qe_function(img, id, &fn) || !qe_decode(img, fn, &code))
      return qe_skip("a headset menu function does not decode");

    const unsigned char *body = img.data + fn.offset;

    for (size_t i = 1; i < code.size(); ++i) {
      if (!qe_get(body, code[i], &dst, &object, &prop) || prop != list_prop)
        continue;

      if (code[i - 1].op != kOpLoadFromEnvironment ||
          body[code[i - 1].at + 1] != object)
        return qe_skip("the list menu is not read from the module scope");

      list_slot = body[code[i - 1].at + 3];
      ++list_hits;
    }
  }

  QeImport list_import = {};

  if (list_hits != 1 ||
      !qe_import(img, menu_factory, list_slot, &list_import) ||
      list_import.interop)
    return qe_skip("no single list menu import");

  uint32_t link_factory = 0, link_module = 0;

  if (!qe_only_function(img, kOpLoadConstString, 2, linking, &link_factory) ||
      !qe_factory_module(table, link_factory, &link_module))
    return qe_skip("no single module exports the link opener");

  std::vector<QeText> texts;
  bool encoded = true;

  auto want = [&texts, &encoded](std::string_view text) {
    for (const QeText &known : texts) {
      if (known.text == text)
        return;
    }

    QeText entry = {text, {}, text.size(), 0};
    bool plain = true;

    for (char c : text)
      plain = plain && (unsigned char)c < 0x80;

    if (plain)
      entry.bytes.assign(text.begin(), text.end());
    else {
      entry.bytes.resize(text.size() * 2);

      if (!utf16_from_utf8(text, entry.bytes.data(), entry.bytes.size(),
                           &entry.units))
        encoded = false;

      entry.bytes.resize(entry.units * 2);
    }

    texts.push_back(entry);
  };

  want(kQeTitle);
  want(kNavIconUri);
  want(kQeControlId);

  for (const QeItem &item : kQeItems) {
    want(item.label);
    want(item.link);
    want(item.icon);
  }

  if (!encoded)
    return qe_skip("a label cannot be stored as UTF-16");

  std::sort(texts.begin(), texts.end(), [](const QeText &a, const QeText &b) {
    return a.bytes.size() != b.bytes.size() ? a.bytes.size() > b.bytes.size()
                                            : a.text < b.text;
  });

  std::vector<QeDonor> donors;

  for (std::string_view name : kQeDonors) {
    QeDonor donor = {};

    if (hermes_find_string(img, name, &donor.id) && donor.id <= 0xFFFF &&
        qe_free_window(img, donor.id, &donor.offset, &donor.length))
      donors.push_back(donor);
  }

  std::sort(donors.begin(), donors.end(),
            [](const QeDonor &a, const QeDonor &b) {
              if (a.length != b.length)
                return a.length > b.length;

              if (a.offset != b.offset)
                return a.offset > b.offset;

              return a.id > b.id;
            });

  if (donors.size() < texts.size())
    return qe_skip("too few spare strings");

  std::vector<QeEdit> edits;

  for (size_t i = 0; i < texts.size(); ++i) {
    const QeDonor &donor = donors[i];
    const QeText &text = texts[i];

    if (donor.length < text.bytes.size() || text.units > 0xFE ||
        donor.offset >= ((size_t)1 << kHbcStringOffsetBits))
      return qe_skip("a spare string is too short");

    texts[i].id = donor.id;

    uint32_t packed = (text.bytes.size() != text.units ? 1u : 0u) |
                      ((uint32_t)donor.offset << 1) |
                      ((uint32_t)text.units << 24);
    std::vector<unsigned char> entry(4);

    for (size_t k = 0; k < 4; ++k)
      entry[k] = (unsigned char)(packed >> (k * 8));

    edits.push_back({img.string_table + (size_t)donor.id * 4, entry});
    edits.push_back({img.string_storage + donor.offset, text.bytes});
  }

  auto id_of = [&texts](std::string_view text) {
    for (const QeText &known : texts) {
      if (known.text == text)
        return known.id;
    }

    return (uint32_t)0;
  };

  if (bar_code.empty() || bar_code[0].op != kOpCreateEnvironment ||
      qe_has_op(bar_code, kOpSwitchImm))
    return qe_skip("the bar module does not start the way we know");

  unsigned char bar_env = bar_body[1];
  std::vector<unsigned char> regs;

  for (size_t r = 0; r + kQeCallArea < bar_fn.frame; ++r) {
    if (r != bar_env && regs.size() < kQeBuilderRegs)
      regs.push_back((unsigned char)r);
  }

  if (regs.size() < kQeBuilderRegs)
    return qe_skip("too few registers in the bar module");

  if ((size_t)bar_fn.env + kQeEnvSlots > 0xFF)
    return qe_skip("the bar module scope is full");

  unsigned char slot_control = bar_fn.env;
  unsigned char slot_source = (unsigned char)(bar_fn.env + 1);
  unsigned char slot_result = (unsigned char)(bar_fn.env + 2);

  unsigned char r_require = regs[0], r_undef = regs[1], r_null = regs[2];
  unsigned char r_jsx = regs[3], r_bind = regs[4], r_button = regs[5];
  unsigned char r_list = regs[6], r_linking = regs[7], r_open = regs[8];
  unsigned char r_items = regs[9], r_object = regs[10], r_aux = regs[11];
  unsigned char r_tmp = regs[12], r_props = regs[13];

  constexpr size_t kItems = std::size(kQeItems);
  QeCode builder;

  qe_op(builder, {kOpLoadParam, r_require, 3});
  qe_op(builder, {kOpLoadConstUndefined, r_undef});
  qe_op(builder, {kOpLoadConstNull, r_null});

  qe_number(builder, r_tmp, jsx_import.module);
  qe_op(builder, {kOpCall2, r_tmp, r_require, r_undef, r_tmp});
  qe_read(builder, r_jsx, r_tmp, jsx);
  qe_read(builder, r_bind, r_jsx, bind);

  qe_number(builder, r_tmp, button_import.module);
  qe_op(builder, {kOpCall2, r_button, r_require, r_undef, r_tmp});

  if (button_import.interop) {
    qe_read(builder, r_tmp, r_button, es_module);
    qe_op(builder, {kOpJmpFalse, 9, r_tmp});
    qe_read(builder, r_button, r_button, def);
  }

  qe_number(builder, r_tmp, list_import.module);
  qe_op(builder, {kOpCall2, r_tmp, r_require, r_undef, r_tmp});
  qe_read(builder, r_list, r_tmp, list_prop);

  qe_number(builder, r_tmp, link_module);
  qe_op(builder, {kOpCall2, r_tmp, r_require, r_undef, r_tmp});
  qe_read(builder, r_linking, r_tmp, linking);
  qe_read(builder, r_open, r_linking, open_url);

  qe_op(builder, {kOpNewArray, r_items, (unsigned char)kItems, 0});

  for (size_t i = 0; i < kItems; ++i) {
    const QeItem &item = kQeItems[i];

    qe_op(builder, {kOpNewObject, r_object});

    qe_load(builder, r_tmp, id_of(item.link));
    qe_put(builder, r_object, r_tmp, id_prop);

    qe_op(builder, {kOpCall3, r_aux, r_bind, r_open, r_linking, r_tmp});
    qe_put(builder, r_object, r_aux, press_prop);

    qe_load(builder, r_tmp, id_of(item.label));
    qe_put(builder, r_object, r_tmp, label_prop);

    qe_op(builder, {kOpNewObject, r_aux});

    qe_load(builder, r_tmp, id_of(item.icon));
    qe_put(builder, r_aux, r_tmp, uri_prop);
    qe_put(builder, r_object, r_aux, left_prop);

    qe_op(builder, {kOpPutOwnByIndex, r_items, r_object, (unsigned char)i});
  }

  qe_op(builder, {kOpNewObject, r_props});

  qe_load(builder, r_tmp, id_of(kQeTitle));
  qe_put(builder, r_props, r_tmp, title_prop);
  qe_put(builder, r_props, r_items, items_prop);

  qe_op(builder, {kOpCall4, r_props, r_bind, r_jsx, r_null, r_list, r_props});

  qe_op(builder, {kOpNewObject, r_object});
  qe_put(builder, r_object, r_tmp, label_prop);

  qe_op(builder, {kOpNewObject, r_aux});

  qe_load(builder, r_tmp, id_of(kNavIconUri));
  qe_put(builder, r_aux, r_tmp, uri_prop);
  qe_put(builder, r_object, r_aux, icon_prop);

  qe_op(builder, {kOpLoadConstTrue, r_tmp});
  qe_put(builder, r_object, r_tmp, visible);
  qe_put(builder, r_object, r_props, get_menu_prop);

  qe_op(builder,
        {kOpCall4, r_object, r_bind, r_jsx, r_null, r_button, r_object});

  qe_op(builder, {kOpNewObject, r_aux});

  qe_load(builder, r_tmp, id_of(kQeControlId));
  qe_put(builder, r_aux, r_tmp, id_prop);
  qe_put(builder, r_aux, r_object, component);

  for (size_t i = 0; i < telemetry_count; ++i)
    qe_put(builder, r_aux, r_tmp, telemetry[i]);

  qe_op(builder, {kOpStoreToEnvironment, bar_env, slot_control, r_aux});

  QeCode new_bar(bar_body, bar_body + bar_code[0].size);

  new_bar.insert(new_bar.end(), builder.begin(), builder.end());
  new_bar.insert(new_bar.end(), bar_body + bar_code[0].size,
                 bar_body + bar_fn.size);

  if (qe_has_frame_call(mapper_code) || qe_has_op(mapper_code, kOpSwitchImm))
    return qe_skip("the state function uses calls we cannot move");

  size_t scope_at = 0, scopes = 0;

  for (size_t i = 0; i < mapper_code.size(); ++i) {
    if (mapper_code[i].op != kOpGetEnvironment)
      continue;

    scope_at = i;
    ++scopes;
  }

  if (scopes != 1 || scope_at + 2 >= mapper_code.size() ||
      mapper_body[mapper_code[scope_at].at + 2] != 0)
    return qe_skip("the state function reads no single module scope");

  unsigned char scope = mapper_body[mapper_code[scope_at].at + 1];
  const QeIns &load = mapper_code[scope_at + 1];
  const QeIns &call = mapper_code[scope_at + 2];

  if (load.op != kOpLoadFromEnvironment || mapper_body[load.at + 2] != scope ||
      call.op != kOpCall2 ||
      mapper_body[call.at + 2] != mapper_body[load.at + 1])
    return qe_skip("the state function does not filter the way we know");

  unsigned char ctl = mapper_body[call.at + 4];
  size_t sources = 0;

  for (size_t i = 0; i < scope_at; ++i) {
    const QeIns &ins = mapper_code[i];

    if (qe_is_jump(ins.op))
      return qe_skip("the state function branches before its filter");

    if (qe_get(mapper_body, ins, &dst, &object, &prop) && dst == ctl)
      sources += prop == controls ? 1 : 2;
    else if (ins.size > 1 && mapper_body[ins.at + 1] == ctl &&
             ins.op != kOpCreateEnvironment)
      sources += 2;
  }

  if (sources != 1)
    return qe_skip("the control list is not read where expected");

  size_t find_at = 0, finds = 0;

  for (size_t i = scope_at + 3; i + 2 < mapper_code.size(); ++i) {
    if (!qe_get(mapper_body, mapper_code[i], &dst, &object, &prop) ||
        object != ctl || prop != find)
      continue;

    find_at = i;
    ++finds;
  }

  if (finds != 1)
    return qe_skip("the state function has no single selection lookup");

  const QeIns &find_get = mapper_code[find_at];
  const QeIns &find_call = mapper_code[find_at + 2];

  if (mapper_code[find_at + 1].op != kOpCreateClosure ||
      find_call.op != kOpCall2 ||
      mapper_body[find_call.at + 2] != mapper_body[find_get.at + 1] ||
      mapper_body[find_call.at + 3] != ctl)
    return qe_skip("the selection lookup is not the shape we know");

  for (const QeIns &ins : mapper_code) {
    if (!qe_is_jump(ins.op))
      continue;

    if (ins.at < load.at || qe_jump_target(mapper_body, ins) < (long)load.at)
      return qe_skip("the state function branches across its filter");
  }

  if (mapper_fn.frame < kQeSmallCallArea ||
      mapper_fn.frame + kQeMapperRegs > kQeFrameMax)
    return qe_skip("the state function frame cannot grow");

  unsigned char t_seen = (unsigned char)(mapper_fn.frame - kQeSmallCallArea);
  unsigned char t_item = (unsigned char)(t_seen + 1);
  unsigned char t_list = (unsigned char)(t_seen + 2);
  unsigned char t_with = (unsigned char)(t_seen + 3);
  QeCode extra;

  qe_op(extra, {kOpLoadFromEnvironment, t_seen, scope, slot_source});

  size_t skip_at = extra.size();

  qe_op(extra, {kOpJStrictEqual, 0, t_seen, ctl});
  qe_op(extra, {kOpLoadFromEnvironment, t_item, scope, slot_control});
  qe_op(extra, {kOpNewArray, t_list, 1, 0});
  qe_op(extra, {kOpPutOwnByIndex, t_list, t_item, 0});
  qe_read(extra, t_item, t_list, concat);
  qe_op(extra, {kOpCall2, t_item, t_item, t_list, ctl});
  qe_op(extra, {kOpStoreToEnvironment, scope, slot_result, t_item});
  qe_op(extra, {kOpStoreToEnvironment, scope, slot_source, ctl});

  extra[skip_at + 1] = (unsigned char)(extra.size() - skip_at);

  qe_op(extra, {kOpLoadFromEnvironment, t_with, scope, slot_result});

  QeCode stock(mapper_body, mapper_body + mapper_fn.size);

  stock[call.at + 4] = t_with;
  stock[find_get.at + 2] = t_with;
  stock[find_call.at + 3] = t_with;

  QeCode new_mapper(stock.begin(), stock.begin() + load.at);

  new_mapper.insert(new_mapper.end(), extra.begin(), extra.end());
  new_mapper.insert(new_mapper.end(), stock.begin() + load.at, stock.end());

  size_t table_at = 0;
  uint32_t sources_listed = 0;

  if (!qe_source_table(img, &table_at, &sources_listed))
    return qe_skip("the function source table is not where expected");

  size_t need = new_bar.size() + new_mapper.size();
  size_t drop = (need + kHbcSourceEntrySize - 1) / kHbcSourceEntrySize;

  if (drop > sources_listed)
    return qe_skip("no spare room for the new bytecode");

  uint32_t kept = sources_listed - (uint32_t)drop;
  size_t base = table_at + (size_t)kept * kHbcSourceEntrySize;
  size_t end = table_at + (size_t)sources_listed * kHbcSourceEntrySize;

  for (uint32_t id = 0; id < img.functions; ++id) {
    QeFunction fn = {};

    if (!qe_function(img, id, &fn))
      return qe_skip("a function header is out of range");

    if (fn.offset < end && fn.offset + fn.size > base)
      return qe_skip("the spare room overlaps bytecode");
  }

  if (base + need > 0x1FFFFFF || new_bar.size() > 0x7FFF ||
      new_mapper.size() > 0x7FFF)
    return qe_skip("a function header does not fit");

  QeCode blob(new_bar);

  blob.insert(blob.end(), new_mapper.begin(), new_mapper.end());

  std::vector<unsigned char> count(4);

  for (size_t k = 0; k < 4; ++k)
    count[k] = (unsigned char)(kept >> (k * 8));

  edits.push_back({base, blob});
  edits.push_back({kHbcSourceCountOffset, count});
  edits.push_back(qe_header(img, bar_fn, base, new_bar.size(), bar_fn.frame,
                            (unsigned char)(bar_fn.env + kQeEnvSlots)));
  edits.push_back(qe_header(
      img, mapper_fn, base + new_bar.size(), new_mapper.size(),
      (unsigned char)(mapper_fn.frame + kQeMapperRegs), mapper_fn.env));

  for (const QeEdit &edit : edits) {
    if (!range_contains(hbc.size, edit.offset, edit.bytes.size()))
      return qe_skip("an edit is out of range");
  }

  for (const QeEdit &edit : edits)
    memcpy(hbc.data + edit.offset, edit.bytes.data(), edit.bytes.size());

  reseal_hbc(hbc, file_length);

  hen_log(INFO,
          "[QuickMenu] Added the toolbox as its own entry: bar module %u, "
          "%lu items, pinned first, %lu bytes from %lu of %u source table "
          "entries, every stock control left alone (%lu edits)",
          bar_module, (unsigned long)kItems, (unsigned long)need,
          (unsigned long)drop, sources_listed, (unsigned long)edits.size());

  return true;
}
}

#endif
