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

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define SCE_HTTP_VERSION_1_1 2
#define SCE_HTTP_METHOD_GET 0
#define SCE_HTTP_METHOD_HEAD 2
#define SCE_HTTP_MAX_REDIRECTS 5
#define SCE_HTTP_TIMEOUT_RESOLVE (10u * 1000u * 1000u)
#define SCE_HTTP_TIMEOUT_CONNECT (30u * 1000u * 1000u)
#define SCE_HTTP_TIMEOUT_IO (60u * 1000u * 1000u)
#define SCE_NET_POOL_SIZE (128 * 1024)
#define SCE_SSL_POOL_SIZE (512 * 1024)
#define SCE_HTTP_POOL_SIZE (512 * 1024)
#define SCE_HTTP_HEADER_MAX (64 * 1024)

#define SCE_APP_INSTALL_PLAYGO_SCENARIO_ID_SIZE 3
#define SCE_APP_INSTALL_CONTENT_ID_SIZE 0x30
#define SCE_APP_INSTALL_LANGUAGE_SIZE 8
#define SCE_APP_INSTALL_NUM_LANGUAGES 30
#define SCE_APP_INSTALL_NUM_IDS 64

struct OrbisKernelSwVersion {
  uint64_t pad0;
  char version_str[0x1C];
  uint32_t version;
  uint64_t pad1;
};

struct app_info {
  int32_t AppId;
  uint8_t _padding0[12];
  char TitleId[10];
  uint8_t _padding1[102];
};

struct launch_uri_params {
  int size;
  int user_id;
};

struct user_service_param {
  uint32_t priority;
};

typedef struct user_service_param user_service_params;

enum SceNetCtlInfoCode {
  NET_CTL_INFO_DEVICE = 1,
  NET_CTL_INFO_ETHER_ADDR = 2,
  NET_CTL_INFO_LINK = 4,
  NET_CTL_INFO_DHCP_HOSTNAME = 12,
  NET_CTL_INFO_IP_ADDRESS = 14
};

typedef union SceNetCtlInfo {
  uint8_t ether_addr[6];
  char ip_address[16];
  char dhcp_hostname[256];
  uint8_t _pad[256];
} SceNetCtlInfo;

#ifdef __ORBIS__

typedef struct {
  int32_t type, request_id, priority, message_id, target_id, user_id;
  int32_t unknown1, unknown2, app_id, error_number, unknown3;
  unsigned char use_icon_uri;
  char message[1024], icon_uri[1024], reserved[1024];
} nexhen_notification;

#endif

#ifdef __PROSPERO__

struct notify_request {
  char useless1[45];
  char message[3075];
};

#endif

typedef char
    SceAppInstallPlayGoScenarioId[SCE_APP_INSTALL_PLAYGO_SCENARIO_ID_SIZE];
typedef char SceAppInstallLanguage[SCE_APP_INSTALL_LANGUAGE_SIZE];
typedef char SceAppInstallContentId[SCE_APP_INSTALL_CONTENT_ID_SIZE];

struct SceAppInstallPkgInfo {
  SceAppInstallContentId content_id;
  int content_type;
  int content_platform;
};

struct SceAppInstallMetaInfo {
  const char *uri;
  const char *ex_uri;
  const char *playgo_scenario_id;
  const char *content_id;
  const char *content_name;
  const char *icon_url;
};

struct SceAppInstallPlayGoInfo {
  SceAppInstallLanguage languages[SCE_APP_INSTALL_NUM_LANGUAGES];
  SceAppInstallPlayGoScenarioId playgo_scenario_ids[SCE_APP_INSTALL_NUM_IDS];
  SceAppInstallContentId content_ids[SCE_APP_INSTALL_NUM_IDS];
  unsigned char unknown[6480];
};

struct SceAppInstallErrorInfo {
  int32_t error_code;
  int32_t version;
  char description[512];
  char type[9];
};

struct SceAppInstallStatusInstalled {
  char status[16];
  char src_type[8];
  uint32_t remain_time;
  uint64_t downloaded_size;
  uint64_t initial_chunk_size;
  uint64_t total_size;
  uint32_t promote_progress;
  struct SceAppInstallErrorInfo error_info;
  int32_t local_copy_percent;
  bool is_copy_only;
};

struct BgftParam {
  int user_id, entitlement_type;
  const char *id, *url, *extra_url, *name, *icon, *sku;
  uint32_t option;
  const char *scenario, *release, *type, *subtype;
  uint64_t size;
};

struct BgftParamEx {
  struct BgftParam param;
  uint32_t slot;
};

struct BgftProgress {
  uint32_t bits;
  int error;
  uint64_t length, transferred, length_total, transferred_total;
  uint32_t index, count, remaining, remaining_total;
  int preparing, copying;
};

struct BgftHeap {
  void *heap;
  size_t size;
};

struct DceQuery {
  uint64_t operation, port, output, size, reserved[2];
};

struct DceFlipStatus {
  uint64_t argument, reserved, count, process_time, submit_time;
  uint32_t buffer, pending, gpu_pending, pending_other;
  uint64_t reserved_tail[2];
};

struct dce_flip_query {
  uint64_t selector;
  uint64_t mask;
  uint64_t output;
  uint64_t reserved[3];
};

struct rnps_decrypt_args {
  void *buffer;
  int size;
  int error;
};

#ifdef __cplusplus
static_assert(sizeof(app_info) == 128);
static_assert(sizeof(BgftParam) == 104 && sizeof(BgftParamEx) == 112);
static_assert(sizeof(BgftProgress) == 64 && offsetof(BgftParam, size) == 96);
static_assert(sizeof(DceQuery) == 48);
static_assert(sizeof(DceFlipStatus) == 72);
#endif

#define SCE_NOTIFICATION_LOCAL_USER_ID_SYSTEM 0xFE

#define SYSTEM_SERVICE_PARAM_ID_SYSTEM_NAME 6

#define KERNEL_PRIO_FIFO_HIGHEST 0x100

#define REGMGR_KEY_HOME_TITLE_IDS 2013448470u

#ifdef __PROSPERO__
#define PROC_VMSPACE_OFFSET 0x200
#define VMSPACE_ROOT_ENTRY 0x08
#define VMSPACE_NUM_ENTRIES 0x1A8
#define VMSPACE_ENTRY_OFFSET 0x58
#define VMSPACE_ENTRY_PROT 0x64
#define VMSPACE_ENTRY_NAME 0x142
#else
#define PROC_VMSPACE_OFFSET 0x168
#define VMSPACE_ROOT_ENTRY 0x00
#define VMSPACE_NUM_ENTRIES 0x100
#define VMSPACE_ENTRY_OFFSET 0x50
#define VMSPACE_ENTRY_PROT 0x5C
#define VMSPACE_ENTRY_NAME 0x8D
#endif

struct lnc_app_param {
  uint32_t size;
  int32_t user_id;
  uint32_t app_opt;
  uint64_t crash_report;
  uint64_t check_flag;
};

#define VMSPACE_ENTRY_START 0x20
#define VMSPACE_ENTRY_END 0x28
#define VMSPACE_PROT_MASK 0x7

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __PROSPERO__
int sceAppInstUtilInitialize(void);
int sceAppInstUtilInstallByPackage(
    struct SceAppInstallMetaInfo *, struct SceAppInstallPkgInfo *,
    struct SceAppInstallPlayGoInfo *);
int sceAppInstUtilGetInstallStatus(
    const char *, struct SceAppInstallStatusInstalled *);
int sceAppInstUtilPauseInstall(const char *);
int sceAppInstUtilResumeInstall(const char *);
int sceAppInstUtilCancelInstall(const char *);
#endif

struct SceSslData {
  char *ptr;
  size_t size;
};
typedef int (*sceNetInitFn)(void);
typedef int (*sceNetPoolCreateFn)(const char *, int, int);
typedef int (*sceSslInitFn)(size_t);
typedef int (*sceHttpInitFn)(int, int, size_t);
typedef int (*sceHttpCreateTemplateFn)(int, const char *, int, int);
typedef int (*sceHttpDeleteTemplateFn)(int);
typedef int (*sceHttpCreateConnectionWithURLFn)(int, const char *, int);
typedef int (*sceHttpDeleteConnectionFn)(int);
typedef int (*sceHttpCreateRequestWithURLFn)(int, int, const char *, uint64_t);
typedef int (*sceHttpDeleteRequestFn)(int);
typedef int (*sceHttpSendRequestFn)(int, const void *, size_t);
typedef int (*sceHttpGetStatusCodeFn)(int, int *);
typedef int (*sceHttpReadDataFn)(int, void *, size_t);
typedef int (*sceHttpGetAllResponseHeadersFn)(int, char **, size_t *);
typedef int (*sceHttpParseResponseHeaderFn)(const char *, size_t, const char *,
                                            const char **, size_t *);
typedef int (*sceHttpSetAutoRedirectFn)(int, int);
typedef int (*sceHttpsSetSslCallbackFn)(int, void *, void *);
typedef int (*sceHttpSetResponseHeaderMaxSizeFn)(int, size_t);
typedef int (*sceHttpSetResolveTimeOutFn)(int, uint32_t);
typedef int (*sceHttpSetConnectTimeOutFn)(int, uint32_t);
typedef int (*sceHttpSetSendTimeOutFn)(int, uint32_t);
typedef int (*sceHttpSetRecvTimeOutFn)(int, uint32_t);
typedef int (*sceHttpsLoadCertFn)(int, int, const struct SceSslData **, const struct SceSslData *,
                   const struct SceSslData *);

#ifdef __ORBIS__
typedef int (*sceBgftServiceInitFn)(struct BgftHeap *);
typedef int (*sceBgftServiceTermFn)(void);
typedef int (*sceBgftServiceIntDownloadRegisterTaskByStorageExFn)(struct BgftParamEx *, int *);
typedef int (*sceBgftServiceIntDebugDownloadRegisterPkgFn)(struct BgftParam *, int *);
typedef int (*sceBgftServiceDownloadStartTaskFn)(int);
typedef int (*sceBgftServiceDownloadGetProgressFn)(int, struct BgftProgress *);
typedef int (*sceBgftServiceDownloadPauseTaskFn)(int);
typedef int (*sceBgftServiceDownloadResumeTaskFn)(int);
typedef int (*sceBgftServiceDownloadStopTaskFn)(int);
typedef int (*sceBgftServiceIntDownloadUnregisterTaskFn)(int);
typedef int (*sceBgftServiceDownloadFindTaskByContentIdFn)(const char *, int, int *);
#endif

#ifdef __PROSPERO__
typedef int (*sceRemoteplayInitializeFn)(void *, size_t);
typedef int (*sceRemoteplayGeneratePinCodeFn)(uint32_t *);
typedef int (*sceRemoteplayConfirmDeviceRegistFn)(int *, int *);
typedef int (*sceRemoteplayNotifyPinCodeErrorFn)(int);
typedef int (*sceRegMgrSetIntFn)(int, int);
typedef int (*sceRegMgrGetBinFn)(int, void *, size_t);
typedef int (*sceRegMgrGetStrFn)(int, char *, size_t);
typedef int (*sceUserServiceGetUserNameFn)(int, char *, size_t);
#endif

int unmount(const char *path, int flags);

int sceKernelLoadStartModule(const char *name, size_t argc, const void *argv,
                             unsigned int flags, int option, int ret);
int sceKernelDlsym(int handle, const char *symbol, void **address);
int sceSysmoduleLoadModuleInternal(uint32_t id);

int sceKernelGetProcessName(int pid, char *name);
void sceKernelSetProcessName(const char *name);

int sceKernelMprotect(void *addr, size_t len, int prot);

int sceKernelGetProsperoSystemSwVersion(struct OrbisKernelSwVersion *sw);

int sceKernelGetCpuTemperature(int *out);
int sceKernelGetSocSensorTemperature(int unk, int *out);
int sceKernelGetCpuFrequency(void);

#ifdef __ORBIS__
__attribute__((weak))
#endif
int sceKernelGetCurrentFanDuty(uint16_t *duty, uint64_t *chassis);

struct thread_cpu_time {
  int state;
  uint32_t tid;
  int64_t user_seconds;
  int64_t user_microseconds;
  int64_t system_seconds;
  int64_t system_microseconds;
};

__attribute__((weak)) int sceKernelGetCpuUsage(struct thread_cpu_time *out,
                                               int *count);
__attribute__((weak)) int sceKernelGetThreadName(uint32_t tid, char *name);

int sceKernelGetHwSerialNumber(char *out);
int sceKernelGetHwModelName(char *out);
int sceSystemServiceParamGetString(int id, char *value, size_t size);

struct SceSystemServiceDisplaySafeAreaInfo {
  float ratio;
  uint8_t reserved[128];
};

__attribute__((weak)) int sceSystemServiceGetDisplaySafeAreaInfo(
    SceSystemServiceDisplaySafeAreaInfo *info);

__attribute__((weak)) int get_page_table_stats(int vm, int type, int *total,
                                               int *free);

int sceNetCtlInit(void);
int sceNetCtlGetInfo(int size, SceNetCtlInfo *info);

int sceNotificationSend(int userId, bool isLogged, const char *toast);

int sceSystemServiceGetAppIdOfBigApp(void);
int sceSystemServiceGetAppIdOfRunningBigApp(void);
int sceSystemServiceGetAppTitleId(int app_id, char *title_id);

__attribute__((weak)) int sceLncUtilKillApp(uint32_t app_id);
__attribute__((weak)) int sceLncUtilGetAppId(const char *title_id);
int sceLncUtilLaunchApp(const char *title_id, const char *argv[],
                        struct lnc_app_param *param);

int sceSystemStateMgrGetCurrentState(void);

int sceUserServiceInitialize(struct user_service_param *param);
int sceUserServiceGetForegroundUser(int *userId);

int sceKernelGetAppInfo(pid_t pid, struct app_info *info);

#ifdef __ORBIS__
int sceKernelSendNotificationRequest(int, nexhen_notification *, size_t, int);
int sceKernelGetSystemSwVersion(struct OrbisKernelSwVersion *sw);
#endif

#ifdef __PROSPERO__
int sceKernelSendNotificationRequest(int device, struct notify_request *request,
                                     size_t size, int blocking);
#endif

#ifdef __cplusplus
}
#endif
