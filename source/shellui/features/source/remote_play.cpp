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

#include "log.h"
#include "system.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "helpers.h"
#include "shellui_hooks.h"
#include "utilities.h"

#include "core.h"

/* The PS5 pairing flow follows etaHEN (LightningMods): the registry switch,
   libSceRemoteplay's own PIN and registration calls, and the account id the
   Remote Play clients ask for. */

#ifdef __ORBIS__

void show_remote_play(MonoObject *scene, MonoObject *) {
  show_message_dialog(
      scene, "Remote Play",
      "Remote Play is unlocked each time " NAME " loads.\n\nTo pair a "
      "device, open Settings > Remote Play Connection Settings > Add Device "
      "and enter the code shown there in your Remote Play app. The user's "
      "account has to be activated first.",
      "OK");
}

#endif

#ifdef __PROSPERO__

namespace {
constexpr long kEnableKey = 0x41810000;
constexpr int kNameKey = 0x7800200, kNameKeyOther = 0x7940200;
constexpr int kAccountKey = 0x7800500, kAccountKeyOther = 0x7940500;
constexpr int kUserSlots = 16;
constexpr int kPaired = 2;
constexpr int kConfirmSeconds = 300;

struct RemotePlayApi {
  sceRemoteplayInitializeFn initialize;
  sceRemoteplayGeneratePinCodeFn pin_code;
  sceRemoteplayConfirmDeviceRegistFn confirm;
  sceRemoteplayNotifyPinCodeErrorFn pin_error;
  sceRegMgrSetIntFn set_int;
  sceRegMgrGetBinFn get_bin;
  sceRegMgrGetStrFn get_str;
  decltype(&sceUserServiceGetForegroundUser) foreground_user;
  sceUserServiceGetUserNameFn user_name;
};

std::atomic_bool confirming{false};
std::atomic_bool confirm_stop{false};

template <typename T>
bool resolve(T &out, std::initializer_list<const char *> libraries,
             const char *name) {
  out = reinterpret_cast<T>(find_symbol(libraries, name));

  if (!out)
    hen_log(ERROR, "[RemotePlay] %s was not found", name);

  return out != nullptr;
}

const RemotePlayApi *remote_play_api() {
  static RemotePlayApi api{};
  static int state = 0;

  if (!state) {
    bool ok = resolve(api.initialize, {"libSceRemoteplay.sprx"},
                      "sceRemoteplayInitialize");

    ok &= resolve(api.pin_code, {"libSceRemoteplay.sprx"},
                  "sceRemoteplayGeneratePinCode");
    ok &= resolve(api.confirm, {"libSceRemoteplay.sprx"},
                  "sceRemoteplayConfirmDeviceRegist");
    ok &= resolve(api.pin_error, {"libSceRemoteplay.sprx"},
                  "sceRemoteplayNotifyPinCodeError");
    ok &= resolve(api.set_int, {"libSceRegMgr.sprx"}, "sceRegMgrSetInt");
    ok &= resolve(api.get_bin, {"libSceRegMgr.sprx"}, "sceRegMgrGetBin");
    ok &= resolve(api.get_str, {"libSceRegMgr.sprx"}, "sceRegMgrGetStr");
    ok &= resolve(api.foreground_user, {"libSceUserService.sprx"},
                  "sceUserServiceGetForegroundUser");
    ok &= resolve(api.user_name, {"libSceUserService.sprx"},
                  "sceUserServiceGetUserName");

    state = ok ? 1 : -1;

    if (ok) {
      int enabled = 0;

      if (sceRegMgrGetInt_Hook(kEnableKey, &enabled) || enabled != 1)
        api.set_int((int)kEnableKey, 1);

      api.initialize(nullptr, 0);
    }
  }

  return state > 0 ? &api : nullptr;
}

int user_key(int slot, int key, int other) {
  return slot < 1 || slot > kUserSlots ? other : (slot - 1) * 0x10000 + key;
}

uint64_t account_id(const RemotePlayApi &api) {
  int user = 0;
  char name[100]{};

  if (api.foreground_user(&user) || api.user_name(user, name, sizeof(name)) ||
      !name[0])
    return 0;

  for (int slot = 0; slot <= kUserSlots; slot++) {
    char stored[100]{};

    if (api.get_str(user_key(slot, kNameKey, kNameKeyOther), stored,
                    sizeof(stored)) ||
        strcmp(stored, name))
      continue;

    uint64_t id = 0;

    api.get_bin(user_key(slot, kAccountKey, kAccountKeyOther), &id, sizeof(id));

    return id;
  }

  return 0;
}

std::string base64(uint64_t value) {
  static const char table[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  uint8_t bytes[9]{};
  std::string out;

  memcpy(bytes, &value, sizeof(value));

  for (int i = 0; i < 9; i += 3) {
    uint32_t triple = bytes[i] << 16 | bytes[i + 1] << 8 | bytes[i + 2];

    out += table[triple >> 18 & 0x3f];
    out += table[triple >> 12 & 0x3f];
    out += table[triple >> 6 & 0x3f];
    out += table[triple & 0x3f];
  }

  out.back() = '=';

  return out;
}

void *confirm_thread(void *) {
  const RemotePlayApi *api = remote_play_api();

  for (int second = 0; api && second < kConfirmSeconds && !confirm_stop;
       second++) {
    int state = -1, error = -1;
    int result = api->confirm(&state, &error);

    if (result) {
      hen_log(ERROR,
              "[RemotePlay] Registration check returned 0x%x (state %d, "
              "error %d)",
              result, state, error);
      break;
    }

    if (state == kPaired) {
      notify("Remote Play device paired");
      break;
    }

    sleep(1);
  }

  confirming = false;

  return nullptr;
}
}

void report(MonoObject *element, const char *row, const char *toast) {
  if (element && set_property_value(element, "SecondTitle",
                                    mono_string_new(Root_Domain, row))) {
    MonoRoot manager(get_property_object(mono_object_get_class(element),
                                         element, "UIManager"));
    MonoRoot key(
        get_property_object(mono_object_get_class(element), element, "Id"));
    void *args[] = {key.get()};

    if (manager.get() && key.get())
      call_method(manager.get(), "ResetMenuItem", 1, args);
  }

  notify("%s", toast);
}

void show_remote_play(MonoObject *, MonoObject *element) {
  const RemotePlayApi *api = remote_play_api();

  if (!api) {
    report(element, "Not available on this firmware",
           "Remote Play pairing is not available on this firmware");
    return;
  }

  uint64_t account = account_id(*api);

  if (!account) {
    hen_log(WARN, "[RemotePlay] The foreground user has no activated account");
    report(element, "This user's account is not activated",
           "Remote Play needs an activated account for this user");
    return;
  }

  confirm_stop = true;

  for (int i = 0; i < 30 && confirming; i++)
    usleep(100000);

  uint32_t pin = 0;

  api->pin_error(1);

  int result = api->pin_code(&pin);

  if (result) {
    hen_log(ERROR, "[RemotePlay] The pairing code request returned 0x%x",
            (unsigned)result);
    report(element, "The console would not give a pairing code",
           "The console would not give a Remote Play pairing code");
    return;
  }

  char row[160], toast[160];

  snprintf(row, sizeof(row), "Code %04u %04u   Account ID %s", pin / 10000,
           pin % 10000, base64(account).c_str());
  snprintf(toast, sizeof(toast), "Remote Play code %04u %04u", pin / 10000,
           pin % 10000);

  report(element, row, toast);

  pthread_t thread;

  confirm_stop = false;
  confirming = true;

  if (pthread_create(&thread, nullptr, confirm_thread, nullptr)) {
    hen_log(WARN, "[RemotePlay] Could not start the registration watcher, "
                  "pairing will not be announced");
    confirming = false;
  } else {
    pthread_detach(thread);
    register_thread(thread);
  }
}

#endif
