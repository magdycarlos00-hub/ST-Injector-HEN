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

// Ported from etaHEN's shellui/src/homeui_nav_patch.cpp.

#include "config.h"
#include "globals.h"
#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "hbc.h"
#include "nav_patch.h"

#ifdef __PROSPERO__
using namespace hbc;

namespace {
struct SourceStrategy {
  const char *name;
  SourceKind kind;
  std::string_view stock_export_alias;
  std::string_view export_alias;
  std::string_view stock_app_error_source;
  std::string_view app_error_source;

  constexpr bool fits() const {
    return export_alias.size() == stock_export_alias.size() &&
           app_error_source.size() <= stock_app_error_source.size();
  }
};

constexpr std::string_view kSourceStockIconOrder =
    R"(["Fps","Search","Settings","Profile"])";
constexpr std::string_view kSourceIconOrder =
    R"(["App","Search","Settings","Profile"])";

static_assert(kSourceIconOrder.size() == kSourceStockIconOrder.size());

constexpr SourceStrategy kLegacy4xSource = {
    "4.x legacy HomeUI",
    SourceKind::LegacyRnps,
    "t.Fps=P",
    "t.App=h",
    "var h=(0,u().memo)((function(){var e=(0,m.default)()"
    ".sendClientApplicationErrorEvent;return u().default.createElement("
    "d.default,{iconId:\"download_error\",onPress:function(){var t=new Error("
    "\"homeui ApplicationErrorEvent test\");e({errorMessage:t.message,"
    "stack:t.stack,severity:\"info\"})},title:\"Trigger AppError\",__source:{"
    "fileName:_,lineNumber:80}})}));t.ApplicationErrorEventTrigger=h;",
    "var h=(0,u().memo)((function(){var "
    "e=(0,f.useInteractivePress)({link:\"" HOMEUI_NAV_URI "\"});return "
    "u().default.createElement(d.default,{iconId:{uri:\"" HOMEUI_NAV_ICON
    "\"},onPress:e,title:\"" HOMEUI_NAV_TITLE
    "\",__source:{fileName:_,lineNumber:80}})}));"
    "t.ApplicationErrorEventTrigger=h;",
};

static_assert(kLegacy4xSource.fits());

constexpr SourceStrategy kLegacy5x7xSource = {
    "5.x-7.x legacy HomeUI",
    SourceKind::LegacyRnps,
    "t.Fps=h",
    "t.App=b",
    "var b=(0,u().memo)((function(){var e=(0,f.default)()"
    ".sendClientApplicationErrorEvent;return u().default.createElement("
    "p.default,{iconId:\"download_error\",onPress:function(){var t=new Error("
    "\"homeui ApplicationErrorEvent test\");e({errorMessage:t.message,"
    "stack:t.stack,severity:\"info\"})},title:\"Trigger AppError\",__source:{"
    "fileName:v,lineNumber:80,columnNumber:10}})}));"
    "t.ApplicationErrorEventTrigger=b;",
    "var b=(0,u().memo)((function(){var "
    "e=(0,c.useInteractivePress)({link:\"" HOMEUI_NAV_URI "\"});return "
    "u().default.createElement(p.default,{iconId:{uri:\"" HOMEUI_NAV_ICON
    "\"},onPress:e,title:\"" HOMEUI_NAV_TITLE
    "\",__source:{fileName:v,lineNumber:80,"
    "columnNumber:10}})}));t.ApplicationErrorEventTrigger=b;",
};

static_assert(kLegacy5x7xSource.fits());

constexpr SourceStrategy kPlainJsSource = {
    "8.x plain-JS HomeUI",
    SourceKind::PlainJs,
    "t.Fps=I",
    "t.App=b",
    "var b=(0,a.memo)((function(){var e=(0,l.default)()"
    ".sendClientApplicationErrorEvent;return(0,f.jsx)(m.default,{"
    "iconId:\"download_error\",onPress:function(){var t=new Error("
    "\"homeui ApplicationErrorEvent test\");e({errorMessage:t.message,"
    "stack:t.stack,severity:\"info\"})},title:\"Trigger AppError\"})}));"
    "t.ApplicationErrorEventTrigger=b;",
    "var b=(0,a.memo)((function(){var "
    "e=(0,d.useInteractivePress)({link:\"" HOMEUI_NAV_URI
    "\"});return(0,f.jsx)(m.default,{iconId:{uri:\"" HOMEUI_NAV_ICON
    "\"},onPress:e,title:\"" HOMEUI_NAV_TITLE
    "\"})}));t.ApplicationErrorEventTrigger=b;",
};

static_assert(kPlainJsSource.fits());

constexpr const SourceStrategy *kSourceStrategies[] = {
    &kLegacy4xSource, &kLegacy5x7xSource, &kPlainJsSource};

bool patch_source_homeui(const BufferView &payload, SourceKind kind) {
  if (!finds_homeui_markers(payload))
    return false;

  const SourceStrategy *strategy = nullptr;
  size_t export_alias = 0;
  size_t app_error_source = 0;

  for (const SourceStrategy *candidate : kSourceStrategies) {
    if (candidate->kind != kind)
      continue;

    if (find_unique(payload, candidate->stock_export_alias, &export_alias) &&
        find_unique(payload, candidate->stock_app_error_source,
                    &app_error_source)) {
      strategy = candidate;
      break;
    }
  }

  if (!strategy) {
    hen_log(WARN,
            "[HomeUI] Home screen bundle matches no known source layout "
            "(kind %d, 0x%lx bytes), leaving it stock",
            (int)kind, (unsigned long)payload.size);
    return false;
  }

  size_t icon_order = 0;

  if (!find_unique(payload, kSourceStockIconOrder, &icon_order)) {
    hen_log(FAIL, "[HomeUI] %s: icon order is not uniquely findable",
            strategy->name);
    return false;
  }

  std::string component(strategy->app_error_source);

  component.resize(strategy->stock_app_error_source.size(), ' ');

  const BytePatch patches[] = {
      {"icon order", icon_order, bytes_of(kSourceStockIconOrder),
       bytes_of(kSourceIconOrder), kSourceIconOrder.size()},
      {"App export", export_alias, bytes_of(strategy->stock_export_alias),
       bytes_of(strategy->export_alias), strategy->export_alias.size()},
      {"AppError component", app_error_source,
       bytes_of(strategy->stock_app_error_source), bytes_of(component),
       component.size()},
  };

  bool wrote = false;

  if (!apply_patches(payload, patches, std::size(patches), "HomeUI",
                     strategy->name, &wrote))
    return true;

  hen_log(PASS,
          wrote ? "[HomeUI] Added the top-nav button to %s"
                : "[HomeUI] %s already has the top-nav button",
          strategy->name);

  return true;
}

#define QUICK_MENU_SKIP "$n"

constexpr std::string_view kQuickMenuRegistryKey =
    R"(keys:["controlCenterFunctionControlSettings"])";
constexpr std::string_view kQuickMenuTable = "=[{registryId:0,id:";
constexpr std::string_view kQuickMenuAnchor =
    "controls/gaming-lounge/index.js\"";
constexpr std::string_view kModulePrefix = "__haul_application.l(";
constexpr std::string_view kModuleTail = "}));";
constexpr std::string_view kBarrelGetter =
    "get FunctionControlListItem(){return ";
constexpr std::string_view kLinkingSuffix = ").LinkingPS";
constexpr std::string_view kLabelStock =
    ",__source:{fileName:c,lineNumber:22,columnNumber:9}},u().I18nPS.t(n))";
constexpr std::string_view kLabelPatched =
    "},0===n.indexOf(\"msgid_\")?u().I18nPS.t(n):n)";

struct SourceModule {
  size_t at;
  size_t size;
  size_t body;

  int id;

  std::string exports;
  std::string require;
  std::string text;
};

bool is_ident(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_' || c == '$';
}

size_t ident_len(std::string_view text, size_t at) {
  size_t n = 0;

  while (at + n < text.size() && is_ident(text[at + n]))
    ++n;

  return n;
}

size_t ident_before(std::string_view text, size_t end) {
  size_t at = end;

  while (at && is_ident(text[at - 1]))
    --at;

  return at;
}

size_t digits_len(std::string_view text, size_t at) {
  size_t n = 0;

  while (at + n < text.size() && text[at + n] >= '0' && text[at + n] <= '9')
    ++n;

  return n;
}

bool expect(std::string_view text, size_t *at, std::string_view want) {
  if (text.compare(*at, want.size(), want) != 0)
    return false;

  *at += want.size();
  return true;
}

bool find_once(std::string_view text, std::string_view needle, size_t *at) {
  size_t hit = text.find(needle);

  if (hit == std::string_view::npos ||
      text.find(needle, hit + 1) != std::string_view::npos)
    return false;

  *at = hit;
  return true;
}

bool shape_at(std::string_view text, size_t at, std::string_view shape,
              size_t *end) {
  for (char c : shape) {
    if (c == '@') {
      size_t len = ident_len(text, at);

      if (!len)
        return false;

      at += len;
    } else if (at >= text.size() || text[at++] != c) {
      return false;
    }
  }

  *end = at;
  return true;
}

bool find_shape(std::string_view text, std::string_view shape, size_t *at,
                size_t *end) {
  std::string_view lead = shape.substr(0, shape.find('@'));
  bool found = false;

  for (size_t from = 0;;) {
    size_t hit = text.find(lead, from);

    if (hit == std::string_view::npos)
      return found;

    from = hit + 1;

    size_t stop = 0;

    if (!shape_at(text, hit, shape, &stop))
      continue;

    if (found)
      return false;

    *at = hit;
    *end = stop;
    found = true;
  }
}

std::string slice(const BufferView &view, size_t at, size_t len) {
  return std::string((const char *)view.data + at, len);
}

bool module_around(std::string_view all, size_t anchor, SourceModule *out) {
  size_t start = all.rfind(kModulePrefix, anchor);
  size_t end = all.find('\0', anchor);

  if (start == std::string_view::npos || end == std::string_view::npos)
    return false;

  out->at = start;
  out->size = end - start;
  out->text = std::string(all.substr(start, end - start));

  std::string_view text = out->text;
  size_t at = kModulePrefix.size();
  size_t digits = digits_len(text, at);

  if (!digits)
    return false;

  out->id = atoi(out->text.c_str() + at);
  at += digits;

  if (!expect(text, &at, ",(function("))
    return false;

  std::string names[3];

  for (int i = 0; i < 3; ++i) {
    size_t len = ident_len(text, at);

    if (!len)
      return false;

    names[i] = std::string(text.substr(at, len));
    at += len;

    if (!expect(text, &at, i < 2 ? "," : "){"))
      return false;
  }

  out->exports = names[1];
  out->require = names[2];
  out->body = at;

  return true;
}

bool find_linking_module(std::string_view all, int *out) {
  bool found = false;

  for (size_t from = 0;;) {
    size_t hit = all.find(kLinkingSuffix, from);

    if (hit == std::string_view::npos)
      return found;

    from = hit + 1;

    size_t digits = 0;

    while (digits < hit && all[hit - digits - 1] >= '0' &&
           all[hit - digits - 1] <= '9')
      ++digits;

    if (!digits || hit - digits == 0 || all[hit - digits - 1] != '(')
      continue;

    int id = atoi(std::string(all.substr(hit - digits, digits)).c_str());

    if (found && id != *out) {
      hen_log(FAIL, "[QuickMenu] LinkingPS is required from both %d and %d",
              *out, id);
      return false;
    }

    *out = id;
    found = true;
  }
}

bool find_control_var(std::string_view text, std::string *out) {
  constexpr std::string_view kCreate = "createElement(";

  for (size_t from = 0;;) {
    size_t hit = text.find(kCreate, from);

    if (hit == std::string_view::npos)
      return false;

    size_t at = hit + kCreate.size();
    size_t len = ident_len(text, at);
    size_t after = at + len;

    if (len && expect(text, &after, ".default,{")) {
      *out = std::string(text.substr(at, len));
      return true;
    }

    from = hit + 1;
  }
}

size_t blank_strings(std::string *text, std::string_view lead) {
  size_t count = 0;

  for (size_t from = 0;;) {
    size_t hit = text->find(lead, from);

    if (hit == std::string::npos)
      break;

    size_t open = hit + lead.size();
    size_t close = text->find('"', open);

    if (close == std::string::npos)
      break;

    text->erase(open, close - open);
    from = open + 1;
    ++count;
  }

  return count;
}

void shorten_getters(std::string *text, const std::string &require,
                     const std::string &keep) {
  constexpr std::string_view kLead = "function ";

  for (size_t from = 0;;) {
    size_t hit = text->find(kLead, from);

    if (hit == std::string::npos)
      break;

    from = hit + 1;

    size_t at = hit + kLead.size();
    size_t name_len = ident_len(*text, at);
    std::string name = text->substr(at, name_len);

    at += name_len;

    if (!name_len || !expect(*text, &at, "(){var e="))
      continue;

    size_t value = at;
    size_t wrap_len = ident_len(*text, at);
    std::string wrapper = text->substr(at, wrap_len);
    bool wrapped = wrapper != require;

    at += wrap_len;

    if (!wrap_len || wrapper == keep || !expect(*text, &at, "("))
      continue;

    if (wrapped && !expect(*text, &at, require + "("))
      continue;

    size_t digits = digits_len(*text, at);

    at += digits;

    if (!digits || !expect(*text, &at, wrapped ? "))" : ")"))
      continue;

    std::string value_text = text->substr(value, at - value);

    if (!expect(*text, &at, ";return " + name + "=function(){return e},e}"))
      continue;

    text->replace(hit, at - hit,
                  "function " + name + "(){return " + value_text + "}");
  }
}

bool build_toolbox_host(SourceModule *host, int barrel, int linking) {
  std::string &text = host->text;
  const std::string &require = host->require;
  size_t at = host->body;

  if (!expect(text, &at, "var "))
    return false;

  at += ident_len(text, at);

  if (!expect(text, &at, "=" + require + "("))
    return false;

  at += digits_len(text, at);

  if (!expect(text, &at, "),"))
    return false;

  size_t wild_len = ident_len(text, at);
  std::string wild = text.substr(at, wild_len);

  at += wild_len;

  if (!wild_len || !expect(text, &at, "=" + require + "("))
    return false;

  size_t getter = 0;

  if (!find_once(text, "(){var e=" + wild + "(" + require + "(", &getter))
    return false;

  size_t react_at = ident_before(text, getter);
  std::string react = text.substr(react_at, getter - react_at);
  std::string control;

  if (react.empty() || !find_control_var(text, &control))
    return false;

  blank_strings(&text, "description:\"");

  size_t anchor = text.find(kQuickMenuAnchor);

  if (anchor == std::string::npos)
    return false;

  size_t close = anchor + kQuickMenuAnchor.size() - 1;
  size_t open = text.rfind('"', close - 1);

  if (open == std::string::npos || !open || text[open - 1] != '=')
    return false;

  size_t file_at = ident_before(text, open - 1);
  std::string file_var = text.substr(file_at, open - 1 - file_at);

  if (file_var.empty())
    return false;

  text.erase(open + 1, close - open - 1);

  std::string prop = "__source:{fileName:" + file_var + ",lineNumber:";

  for (size_t hit = 0; (hit = text.find(prop)) != std::string::npos;) {
    size_t end = text.find('}', hit);

    if (end == std::string::npos)
      return false;

    size_t start = hit && text[hit - 1] == ',' ? hit - 1 : hit;

    text.erase(start, end + 1 - start);
  }

  shorten_getters(&text, require, wild);

  if (text.size() < kModuleTail.size() ||
      text.compare(text.size() - kModuleTail.size(), kModuleTail.size(),
                   kModuleTail) != 0)
    return false;

  std::string component =
      "," + host->exports + "." QUICK_MENU_ID "=function(){var R=" + react +
      "().default,k=" + require + "(" + std::to_string(barrel) +
      "),d=\"" HOMEUI_NAV_ICON_DIR "\";return R.createElement(" + control +
      ".default,{label:\"" NAME_SYM "\",icon:{uri:d+\"" HOMEUI_NAV_ICON_FILE
      "\"},menuWidth:652,getMenu:m=>R.createElement(R.Fragment,null,"
      "R.createElement(k.FunctionControlHeader,{title:\"" NAME_SYM "\"}),"
      "[[\"1\",\"Toolbox\",\"" HOMEUI_NAV_ICON_FILE "\"],"
      "[\"payloads\",\"Payloads\",\"" HOMEUI_NAV_ITEM_ICON_1 "\"],"
      "[\"plugins\",\"Plugins\",\"" HOMEUI_NAV_ITEM_ICON_2 "\"],"
      "[\"cheats\",\"Cheats\",\"" HOMEUI_NAV_ITEM_ICON_3 "\"],"
      "[\"pkg\",\"Package Installer\",\"" HOMEUI_NAV_ITEM_ICON_4 "\"],"
      "[\"config\",\"Configuration\",\"" HOMEUI_NAV_ITEM_ICON_5 "\"]]"
      ".map(o=>R.createElement(k.FunctionControlListItem,{key:o[0],"
      "id:o[0],type:k.FC_TYPE.BUTTON,label:o[1],"
      "leftImageUri:{uri:d+o[2]},onPress(){m.closeMenu()," +
      require + "(" + std::to_string(linking) +
      ").LinkingPS.openURL(\"" HOMEUI_NAV_URI_PREFIX "\"+o[0])}})))})}";

  text.insert(text.size() - kModuleTail.size(), component);

  return true;
}

int quick_menu_slot() {
  int slot = config_integer(QUICK_MENU_SLOT_KEY, 0);

  return slot < 0 ? 0 : slot > QUICK_MENU_SLOTS ? QUICK_MENU_SLOTS : slot;
}

bool build_toolbox_table(SourceModule *table, int host) {
  std::string &text = table->text;
  size_t keys = 0;
  size_t tail = 0;
  size_t tail_end = 0;
  size_t unused = 0;

  if (!find_shape(text,
                  "{var @=Object.keys(e);if(Object.getOwnPropertySymbols)",
                  &keys, &unused) ||
      !find_shape(text, "Object.getOwnPropertyDescriptor(@,t))}))}return e}",
                  &tail, &tail_end))
    return false;

  constexpr std::string_view kMergeArgs = "(e){for(var t=1;";

  size_t start = text.rfind("function ", keys);
  size_t args = text.find(kMergeArgs, keys);

  if (start == std::string::npos || args == std::string::npos || args > tail)
    return false;

  size_t merge_at = ident_before(text, args);
  std::string merge = text.substr(merge_at, args - merge_at);

  if (merge.empty())
    return false;

  text.replace(start, tail_end - start,
               "function " + merge +
                   "(){return Object.assign.apply(0,arguments)}");

  size_t at = 0;

  if (!find_once(text, ".default.home,", &at))
    return false;

  at = ident_before(text, at);

  if (at < 2 || text.compare(at - 2, 2, "=[") != 0)
    return false;

  text.insert(at, "{id:\"" QUICK_MENU_ID "\",Component:" + table->require +
                      "(" + std::to_string(host) +
                      ")." QUICK_MENU_ID ",telemetryName:\"" QUICK_MENU_ID
                      "\",telemetryInteractCta:\"" QUICK_MENU_ID
                      "\",locationScene:\"function control:" QUICK_MENU_ID
                      "\"},");

  if (!find_once(text, kQuickMenuTable, &at))
    return false;

  text.insert(at + 2, "{registryId:-1,id:\"" QUICK_MENU_ID
                      "\",label:\"" HOMEUI_NAV_TITLE
                      "\",iconId:\"settings\",isDefault:!0,isRequired:!0},");

  constexpr std::string_view kRequired = ".requiredControlIds=";
  bool sliced = false;

  for (size_t from = 0; !sliced;) {
    size_t hit = text.find(kRequired, from);

    if (hit == std::string::npos)
      return false;

    from = hit + 1;

    size_t value = hit + kRequired.size();
    size_t len = ident_len(text, value);

    if (len && value + len < text.size() && text[value + len] == ';') {
      text.insert(value + len, ".slice(1)");
      sliced = true;
    }
  }

  size_t end = 0;

  if (!find_shape(text,
                  "(e,t,@){var @=function(t,@){return "
                  "e.indexOf(t.id)-e.indexOf(@.id)}",
                  &at, &end))
    return false;

  at = text.find('{', at);
  text.insert(at + 1, "e.indexOf(\"" QUICK_MENU_ID
                      "\")<0&&(e=e.slice(),e.splice(" +
                          std::to_string(quick_menu_slot()) +
                          ",0,\"" QUICK_MENU_ID "\"));");

  if (!find_shape(text,
                  "{var t=e.controls,@=e.customControls,@=e."
                  "preCustomizedControls,",
                  &at, &end))
    return false;

  text.insert(at + 1,
              "console.log(\"" QUICK_MENU_SLOT_MARK "\"+e.controls.filter("
              "x=>!x.unavailable).findIndex(x=>\"" QUICK_MENU_ID "\"==x.id));");

  return true;
}

bool build_toolbox_registry(SourceModule *registry) {
  std::string &text = registry->text;

  if (text.find(QUICK_MENU_SKIP) != std::string::npos)
    return false;

  blank_strings(&text, "description:\"");

  size_t at = 0;

  if (!find_once(text, "=this;", &at))
    return false;

  text.insert(at + 5, "," QUICK_MENU_SKIP "=r=>\"" QUICK_MENU_ID "\"!=r.id");

  for (std::string_view name :
       {"this.getFCSettings=function(", "this.setFCSettings=function("}) {
    if (!find_once(text, name, &at))
      return false;

    at += name.size();

    size_t len = ident_len(text, at);
    std::string list = text.substr(at, len);

    at += len;

    if (!len || !expect(text, &at, "){"))
      return false;

    text.insert(at, list + "=" + list + ".filter(" QUICK_MENU_SKIP ");");
  }

  constexpr std::string_view kControls = "this.customControls=";

  if (!find_once(text, kControls, &at))
    return false;

  at += kControls.size();

  size_t len = ident_len(text, at);

  if (!len)
    return false;

  text.insert(at + len, ".filter(" QUICK_MENU_SKIP ")");

  return true;
}

constexpr std::string_view kCustomizeAnchor = "DragAndDrop/Control/index.tsx\"";
constexpr std::string_view kCustomizeLookup = ".IconPS.getImageSource(";
constexpr std::string_view kCustomizeReturn = "return ";
constexpr std::string_view kCustomizeIconId = "settings";

struct TextEdit {
  size_t at;
  size_t remove;
  std::string insert;
};

bool build_customize_control(const BufferView &payload, size_t *at,
                             std::string *out) {
  size_t anchor = 0;

  if (!find_unique(payload, kCustomizeAnchor, &anchor))
    return false;

  size_t start = 0;
  bool found = false;

  for (size_t from = 0;;) {
    size_t hit = 0;

    if (!find_from(payload, kModulePrefix, from, &hit) || hit > anchor)
      break;

    start = hit;
    found = true;
    from = hit + 1;
  }

  const void *nul = memchr(payload.data + anchor, '\0', payload.size - anchor);

  if (!found || !nul)
    return false;

  std::string text =
      slice(payload, start,
            (size_t)((const unsigned char *)nul - payload.data) - start);

  size_t close = anchor - start + kCustomizeAnchor.size() - 1;
  size_t open = text.rfind('"', close - 1);

  if (open == std::string::npos || !open || text[open - 1] != '=')
    return false;

  size_t lookup = text.find(kCustomizeLookup);

  if (lookup == std::string::npos ||
      text.find(kCustomizeLookup, lookup + 1) != std::string::npos)
    return false;

  size_t arg = lookup + kCustomizeLookup.size();
  size_t len = 0;

  while (arg + len < text.size() &&
         (isalnum((unsigned char)text[arg + len]) || text[arg + len] == '_' ||
          text[arg + len] == '$'))
    ++len;

  if (!len || arg + len >= text.size() || text[arg + len] != ',')
    return false;

  std::string var = text.substr(arg, len);
  size_t ret = text.rfind(kCustomizeReturn, lookup);

  if (ret == std::string::npos || lookup - ret > 24)
    return false;

  std::string button = ",icon:" + var + ",";
  size_t icon = text.find(button);

  if (icon == std::string::npos ||
      text.find(button, icon + 1) != std::string::npos)
    return false;

  std::string pick = "\"" + std::string(kCustomizeIconId) + "\"===" + var +
                     "?{uri:\"" HOMEUI_NAV_ICON "\"}:";
  size_t growth = pick.size() * 2 - 1;
  size_t literal = close - open - 1;

  if (literal < growth)
    return false;

  TextEdit edits[] = {
      {open + 1, growth, ""},
      {ret, kCustomizeReturn.size(), "return" + pick},
      {icon + 6, 0, pick},
  };

  std::sort(std::begin(edits), std::end(edits),
            [](const TextEdit &a, const TextEdit &b) { return a.at > b.at; });

  size_t size = text.size();

  for (const TextEdit &edit : edits)
    text.replace(edit.at, edit.remove, edit.insert);

  if (text.size() != size)
    return false;

  *at = start;
  *out = text;

  return true;
}

bool patch_source_quick_menu(const BufferView &payload) {
  std::string_view all((const char *)payload.data, payload.size);
  size_t registry_at = 0;

  if (!find_unique(payload, kQuickMenuRegistryKey, &registry_at))
    return false;

  SourceModule host{};
  SourceModule table{};
  SourceModule registry{};
  SourceModule barrel{};
  size_t host_at = 0;
  size_t table_at = 0;
  size_t barrel_at = 0;
  int linking = 0;

  if (!find_unique(payload, kQuickMenuAnchor, &host_at) ||
      !module_around(all, host_at, &host) ||
      !find_unique(payload, kQuickMenuTable, &table_at) ||
      !module_around(all, table_at, &table) ||
      !module_around(all, registry_at, &registry) ||
      !find_unique(payload, kBarrelGetter, &barrel_at) ||
      !module_around(all, barrel_at, &barrel) ||
      !find_linking_module(all, &linking)) {
    hen_log(FAIL, "[QuickMenu] The quick menu modules are not where we look, "
                  "leaving it stock");
    return true;
  }

  struct Built {
    const char *name;
    SourceModule *module;
    bool ok;
  };

  Built built[] = {
      {"toolbox control", &host, build_toolbox_host(&host, barrel.id, linking)},
      {"control table", &table, build_toolbox_table(&table, host.id)},
      {"layout store", &registry, build_toolbox_registry(&registry)},
  };

  constexpr size_t kBuilt = std::size(built);
  std::string customize;
  std::string label(kLabelPatched);
  BytePatch patches[kBuilt + 2];
  size_t count = 0;

  for (Built &entry : built) {
    SourceModule &module = *entry.module;

    if (!entry.ok || module.text.size() > module.size) {
      hen_log(FAIL,
              "[QuickMenu] %s (module %d) %s, leaving the quick menu stock",
              entry.name, module.id,
              entry.ok ? "does not fit" : "is not the shape we know");
      return true;
    }

    module.text.resize(module.size, ' ');
    patches[count++] = {entry.name,  module.at, nullptr, bytes_of(module.text),
                        module.size, true};
  }

  size_t label_at = 0;

  if (find_unique(payload, kLabelStock, &label_at)) {
    label.resize(kLabelStock.size(), ' ');
    patches[count++] = {"Customize label", label_at, bytes_of(kLabelStock),
                        bytes_of(label), label.size()};
  } else {
    hen_log(WARN, "[QuickMenu] The Customize label is not the shape we know, "
                  "it keeps the stock lookup");
  }

  size_t customize_at = 0;

  if (build_customize_control(payload, &customize_at, &customize))
    patches[count++] = {"Customize icon",    customize_at,     nullptr,
                        bytes_of(customize), customize.size(), true};
  else
    hen_log(WARN, "[QuickMenu] The Customize control is not the shape we "
                  "know, it keeps the stock icon");

  bool wrote = false;

  if (!apply_patches(payload, patches, count, "QuickMenu", "quick menu",
                     &wrote))
    return true;

  hen_log(INFO,
          wrote ? "[QuickMenu] Added the toolbox as its own entry in module "
                  "%d at slot %d, Game Base left stock"
                : "[QuickMenu] Toolbox entry already present in module %d",
          host.id, quick_menu_slot());

  return true;
}
}

namespace hbc {
bool patch_source_bundle(const BufferView &payload, SourceKind kind) {
  if (patch_source_homeui(payload, kind))
    return true;

  if (kind == SourceKind::LegacyRnps && patch_source_quick_menu(payload))
    return true;

  hen_log(WARN,
          "[RNPS] Not a known home screen or quick menu bundle (JS "
          "source, 0x%lx bytes)",
          (unsigned long)payload.size);

  return false;
}
}

#endif
