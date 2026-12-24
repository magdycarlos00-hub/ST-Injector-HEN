#include "globals.h"
#include "system_includes.h"
#include "version.h"
#include "xml.h"

#include "defs.h"
#include "funcs.h"
#include "toolbox_internal.h"

namespace {
void append_lines(XMLDocument &doc, XMLElement *list, const char *prefix,
                  const std::vector<std::string> &lines, bool centered = true) {
  if (centered)
    list->SetAttribute("style", "center");

  for (size_t i = 0; i < lines.size(); i++) {
#ifdef __ORBIS__
    if (i > 0)
      add_label(doc, list,
                (std::string(prefix) + "_spacing" + std::to_string(i)).c_str(),
                "\xC2\xA0", centered);
#endif

    add_label(doc, list, (std::string(prefix) + std::to_string(i + 1)).c_str(),
              lines[i].c_str(), centered);
  }
}
}

void append_about_page(XMLDocument &doc, XMLElement *list, const char *page) {
  if (strcmp(page, "id_credits") != 0)
    return;

  std::vector<std::string> lines = {
      std::string(DISPLAY_NAME " ") + version_name + " (Build " + build_number +
          ")",
      "PS4 4.74 - 14.04 Homebrew Enabler",
      "GitHub: github.com/magdycarlos00-hub/ST-Injector-HEN",
      "Host: magdycarlos00-hub.github.io/PS4-webkitty",
  };

  append_lines(doc, list, page, lines, true);
}

void append_qr_text(XMLDocument &, XMLElement *, const char *) {}
