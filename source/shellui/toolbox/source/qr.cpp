#include "config.h"
#include "globals.h"
#include "ipc.h"
#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "nav_patch.h"
#include "overlay.h"
#include "shellui_hooks.h"
#include "ui.h"
#include "utilities.h"

bool is_qr_row(const std::string &) { return false; }

bool create_qr_row(MonoObject *, const std::string &) { return true; }

void sync_qr_page(MonoObject *, const std::string &) {}
