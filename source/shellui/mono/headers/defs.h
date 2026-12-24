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

// https://github.com/OSM-Made/StubMaker/blob/Fury/Include/Defs/monosgenDefs.h

#pragma once
#include "globals.h"

typedef int gboolean;
typedef int gint;
typedef unsigned int guint;
typedef short gshort;
typedef unsigned short gushort;
typedef long glong;
typedef unsigned long gulong;
typedef void *gpointer;
typedef const void *gconstpointer;
typedef char gchar;
typedef unsigned char guchar;

typedef int8_t gint8;
typedef uint8_t guint8;
typedef int16_t gint16;
typedef uint16_t guint16;
typedef int32_t gint32;
typedef uint32_t guint32;
typedef int64_t gint64;
typedef uint64_t guint64;
typedef float gfloat;
typedef double gdouble;
typedef uint16_t gunichar2;

typedef guint32 mono_array_size_t;
typedef gint32 mono_array_lower_bound_t;

#define MONO_ZERO_LEN_ARRAY 1

#if defined(_MSC_VER) && defined(PLATFORM_IPHONE_XCOMP)
#define USE_UINT8_BIT_FIELD(type, field) guint8 field
#else
#define USE_UINT8_BIT_FIELD(type, field) type field
#endif

typedef struct _GPtrArray GPtrArray;

struct _GPtrArray {
  gpointer *pdata;
  guint len;
};

struct MonoDomain;
struct MonoAssembly;
struct MonoImage;

struct MonoMethodSignature;
struct MonoMethodDesc;
struct MonoClassField;
struct MonoProperty;
struct MonoEvent;
struct MonoThreadsSync;
struct MonoThread;
struct MonoRuntimeGenericContext;
struct MonoMarshalType;
struct MonoGenericClass;
struct MonoGenericContainer;
struct MonoClassRuntimeInfo;
struct MonoClassExt;
struct MonoArrayType;
struct MonoGenericParam;
struct MonoCustomMod;
struct MonoClass;
struct MonoType;
struct MonoMethod;
struct MonoVTable;

typedef enum {
  MONO_TYPE_END = 0x00,
  MONO_TYPE_VOID = 0x01,
  MONO_TYPE_BOOLEAN = 0x02,
  MONO_TYPE_CHAR = 0x03,
  MONO_TYPE_I1 = 0x04,
  MONO_TYPE_U1 = 0x05,
  MONO_TYPE_I2 = 0x06,
  MONO_TYPE_U2 = 0x07,
  MONO_TYPE_I4 = 0x08,
  MONO_TYPE_U4 = 0x09,
  MONO_TYPE_I8 = 0x0a,
  MONO_TYPE_U8 = 0x0b,
  MONO_TYPE_R4 = 0x0c,
  MONO_TYPE_R8 = 0x0d,
  MONO_TYPE_STRING = 0x0e,
  MONO_TYPE_PTR = 0x0f,
  MONO_TYPE_BYREF = 0x10,
  MONO_TYPE_VALUETYPE = 0x11,
  MONO_TYPE_CLASS = 0x12,
  MONO_TYPE_VAR = 0x13,
  MONO_TYPE_ARRAY = 0x14,
  MONO_TYPE_GENERICINST = 0x15,
  MONO_TYPE_TYPEDBYREF = 0x16,
  MONO_TYPE_I = 0x18,
  MONO_TYPE_U = 0x19,
  MONO_TYPE_FNPTR = 0x1b,
  MONO_TYPE_OBJECT = 0x1c,
  MONO_TYPE_SZARRAY = 0x1d,
  MONO_TYPE_MVAR = 0x1e,
  MONO_TYPE_CMOD_REQD = 0x1f,
  MONO_TYPE_CMOD_OPT = 0x20,
  MONO_TYPE_INTERNAL = 0x21,

  MONO_TYPE_MODIFIER = 0x40,
  MONO_TYPE_SENTINEL = 0x41,
  MONO_TYPE_PINNED = 0x45,

  MONO_TYPE_ENUM = 0x55
} MonoTypeEnum;

struct MonoCustomMod {
  unsigned int required : 1;
  unsigned int token : 31;
};

struct MonoType {
  union {
    MonoClass *klass;
    MonoType *type;
    MonoArrayType *array;
    MonoMethodSignature *method;
    MonoGenericParam *generic_param;
    MonoGenericClass *generic_class;
  } data;

  unsigned int attrs : 16;
  MonoTypeEnum type : 8;
  unsigned int num_mods : 6;
  unsigned int byref : 1;
  unsigned int pinned : 1;
  MonoCustomMod modifiers[MONO_ZERO_LEN_ARRAY];
};

struct MonoClass {
  MonoClass *element_class;

  MonoClass *cast_class;

  MonoClass **supertypes;
  guint16 idepth;

  guint8 rank;

  int instance_size;

  USE_UINT8_BIT_FIELD(guint, inited : 1);

  USE_UINT8_BIT_FIELD(guint, init_pending : 1);

  USE_UINT8_BIT_FIELD(guint, size_inited : 1);
  USE_UINT8_BIT_FIELD(guint, valuetype : 1);
  USE_UINT8_BIT_FIELD(guint, enumtype : 1);
  USE_UINT8_BIT_FIELD(guint, blittable : 1);
  USE_UINT8_BIT_FIELD(guint, unicode : 1);
  USE_UINT8_BIT_FIELD(guint, wastypebuilder : 1);

  guint8 min_align;

  USE_UINT8_BIT_FIELD(guint, packing_size : 4);
  USE_UINT8_BIT_FIELD(guint, has_unity_native_intptr : 1);

  USE_UINT8_BIT_FIELD(guint, ghcimpl : 1);
  USE_UINT8_BIT_FIELD(guint, has_finalize : 1);
  USE_UINT8_BIT_FIELD(guint, marshalbyref : 1);
  USE_UINT8_BIT_FIELD(guint, contextbound : 1);
  USE_UINT8_BIT_FIELD(guint, delegate : 1);
  USE_UINT8_BIT_FIELD(guint, gc_descr_inited : 1);
  USE_UINT8_BIT_FIELD(guint, has_cctor : 1);
  USE_UINT8_BIT_FIELD(guint, has_references : 1);

  USE_UINT8_BIT_FIELD(guint, has_static_refs : 1);
  USE_UINT8_BIT_FIELD(guint, no_special_static_fields : 1);

  USE_UINT8_BIT_FIELD(guint, is_com_object : 1);
  USE_UINT8_BIT_FIELD(guint, nested_classes_inited : 1);
  USE_UINT8_BIT_FIELD(guint, interfaces_inited : 1);
  USE_UINT8_BIT_FIELD(guint, simd_type : 1);
  USE_UINT8_BIT_FIELD(guint, is_generic : 1);
  USE_UINT8_BIT_FIELD(guint, is_inflated : 1);

  guint8 exception_type;

  MonoClass *parent;
  MonoClass *nested_in;

  MonoImage *image;
  const char *name;
  const char *name_space;

  guint32 type_token;
  int vtable_size;

  guint16 interface_count;
  guint16 interface_id;
  guint16 max_interface_id;

  guint16 interface_offsets_count;
  MonoClass **interfaces_packed;
  guint16 *interface_offsets_packed;
  guint8 *interface_bitmap;

  MonoClass **interfaces;

  union {
    int class_size;
    int element_size;
    int generic_param_token;
  } sizes;

  guint32 flags;

  struct {
    guint32 first, count;
  } field, method;

  MonoMarshalType *marshal_info;

  MonoClassField *fields;

  MonoMethod **methods;

  MonoType this_arg;
  MonoType byval_arg;

  MonoGenericClass *generic_class;
  MonoGenericContainer *generic_container;

  void *reflection_info;

  void *gc_descr;

  MonoClassRuntimeInfo *runtime_info;

  MonoClass *next_class_cache;

  MonoMethod **vtable;

  MonoClassExt *ext;
};

struct MonoVTable {
  MonoClass *klass;

  void *gc_descr;
  MonoDomain *domain;
  gpointer data;
  gpointer type;
  guint8 *interface_bitmap;
  guint16 max_interface_id;
  guint8 rank;
  USE_UINT8_BIT_FIELD(guint, remote : 1);
  USE_UINT8_BIT_FIELD(guint, initialized : 1);
  USE_UINT8_BIT_FIELD(guint, init_failed : 1);
  guint32 imt_collisions_bitmap;
  MonoRuntimeGenericContext *runtime_generic_context;

  gpointer vtable[MONO_ZERO_LEN_ARRAY];
};

struct MonoObject {
  MonoVTable *vtable;
  MonoThreadsSync *synchronisation;
};

struct MonoString {
  MonoObject object;
  gint32 length;
  gunichar2 chars[MONO_ZERO_LEN_ARRAY];
};

struct MonoArrayBounds {
  mono_array_size_t length;
  mono_array_lower_bound_t lower_bound;
};

struct MonoArray {
  MonoObject obj;

  MonoArrayBounds *bounds;

  mono_array_size_t max_length;
  double vector[MONO_ZERO_LEN_ARRAY];
};

struct MonoMethod {
  guint16 flags;
  guint16 iflags;
  guint32 token;
  MonoClass *klass;
  MonoMethodSignature *signature;

  const char *name;

  unsigned int inline_info : 1;
  unsigned int inline_failure : 1;
  unsigned int wrapper_type : 5;
  unsigned int string_ctor : 1;
  unsigned int save_lmf : 1;
  unsigned int dynamic : 1;
  unsigned int is_generic : 1;
  unsigned int is_inflated : 1;
  unsigned int skip_visibility : 1;
  unsigned int verification_success : 1;

  unsigned int is_mb_open : 1;

  signed int slot : 17;
};

typedef void MonoMethodHeader;

struct MonoMethodNormal {
  MonoMethod method;
  MonoMethodHeader *header;
};

struct MonoMethodPInvoke {
  MonoMethod method;
  gpointer addr;

  guint16 piflags;
  guint16 implmap_idx;
};

struct MonoGenericInst {
  guint id;
  guint type_argc : 22;
  guint is_open : 1;
  MonoType *type_argv[MONO_ZERO_LEN_ARRAY];
};

struct MonoGenericContext {
  MonoGenericInst *class_inst;
  MonoGenericInst *method_inst;
};

struct MonoMethodInflated {
  union {
    MonoMethod method;
    MonoMethodNormal normal;
    MonoMethodPInvoke pinvoke;
  } method;

  MonoMethod *declaring;
  MonoGenericContext context;
};

typedef struct _MonoException MonoException;

struct _MonoException {
  MonoObject object;
  MonoType *type;
  char *message;
  MonoString *toString;
  MonoException *inner_ex;
  char *help_link;
  char *class_name;
  char *stack_trace;
  char *remote_stack_trace;
  int remote_stack_index;
  gpointer dynamic_methods;
  MonoObject *source;
  gpointer hresult;
  gpointer *data;
  MonoMethod *exception_ctor;
  gpointer unity_extended_info;
};

#define MONO_PUBLIC_KEY_TOKEN_LENGTH 17

struct MonoAssemblyName {
  const char *name;
  const char *culture;
  const char *hash_value;
  const guint8 *public_key;
  guchar public_key_token[MONO_PUBLIC_KEY_TOKEN_LENGTH];
  guint32 hash_alg;
  guint32 hash_len;
  guint32 flags;
  guint16 major, minor, build, revision;
};

struct MonoReflectionType {
  MonoObject object;
  MonoType *type;
};

struct MonoReflectionMethod {
  MonoObject object;
  MonoMethod *method;
  MonoString *name;
  MonoReflectionType *reftype;
};

struct MonoDelegate {
  MonoObject object;

  gpointer method_ptr;

  gpointer invoke_impl;
  MonoObject *target;
  MonoMethod *method;
  gpointer delegate_trampoline;

  gpointer extra_arg;

  guint8 **method_code;
  gpointer interp_method;

  gpointer interp_invoke_impl;
  MonoReflectionMethod *method_info;
  MonoReflectionMethod *original_method_info;
  MonoObject *data;
  bool method_is_virtual;
};

typedef struct {
  guint32 flags;
  gint32 exvar_offset;
  gpointer try_start;
  gpointer try_end;
  gpointer handler_start;

  int clause_index;
  uint32_t try_offset;
  uint32_t try_len;
  uint32_t handler_offset;
  uint32_t handler_len;

  union {
    MonoClass *catch_class;
    gpointer filter;
    gpointer handler_end;
  } data;
} MonoJitExceptionInfo;

struct MonoJitInfo {
  union {
    MonoMethod *method;
    MonoImage *image;
    void *aot_info;
    void *tramp_info;
  } d;

  union {
    MonoJitInfo *next_jit_code_hash;
    MonoJitInfo *next_tombstone;
  } n;

  gpointer code_start;
  guint32 unwind_info;
  int code_size;
  guint32 num_clauses : 15;

  gboolean domain_neutral : 1;
  gboolean has_generic_jit_info : 1;
  gboolean has_try_block_holes : 1;
  gboolean has_arch_eh_info : 1;
  gboolean has_thunk_info : 1;
  gboolean has_unwind_info : 1;
  gboolean from_aot : 1;
  gboolean from_llvm : 1;
  gboolean dbg_attrs_inited : 1;
  gboolean dbg_hidden : 1;

  gboolean async : 1;
  gboolean dbg_step_through : 1;
  gboolean dbg_non_user_code : 1;

  gboolean is_trampoline : 1;

  gboolean is_interp : 1;

  gpointer gc_info;

  gpointer seq_points;

  MonoJitExceptionInfo clauses[MONO_ZERO_LEN_ARRAY];
};

typedef enum {
  MONO_IMAGE_OK,
  MONO_IMAGE_ERROR_ERRNO,
  MONO_IMAGE_MISSING_ASSEMBLYREF,
  MONO_IMAGE_IMAGE_INVALID
} MonoImageOpenStatus;

inline const char *pui_root = "Sce.PlayStation.PUI";
inline const char *pui_ui2 = "Sce.PlayStation.PUI.UI2";
inline const char *pui_ui3 = "Sce.PlayStation.PUI.UI3";
inline constexpr const char *appsystem_namespace = "Sce.Vsh.ShellUI.AppSystem";
inline constexpr const char *Sysinfo = "SystemSoftwareVersionInfo";
inline constexpr const char *update_confirm_text =
    "Download and install the latest " NAME "?";

#ifdef __PROSPERO__
inline const char *SettingsPage_dec = "SettingPage";
inline const char *SettingsPlugin_dec = "SettingsPlugin";
inline const char *cxml_dec = "CxmlUri";
inline const char *GetManifestResourceStream_dec = "GetManifestResourceStream";
inline const char *RuntimeAssembly_dec = "RuntimeAssembly";
inline const char *sys_reflection_dec = "System.Reflection";

inline const char *debug_settings_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.DebugSettings."
    "data.debug_settings.xml";

inline const char *debug_settings_game_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.DebugSettings."
    "data.debug_settings_game.xml";

inline const char *pkg_installer_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.pkg_installer."
    "xml";
inline const char *pkg_queue_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.pkg_queue.xml";

inline const char *payloads_settings_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.payloads.xml";
inline const char *payload_list_settings_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.payload_list."
    "xml";
inline const char *manager_payloads_settings_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins."
    "manager_payloads.xml";
inline const char *auto_payloads_settings_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.auto_payloads."
    "xml";
inline const char *plugins_settings_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.plugins.xml";
inline const char *cheats_settings_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.cheats.xml";
inline const char *config_settings_xml =
    "Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.config.xml";
inline const char *toolbox_entry_id = "id_game";
inline const char *toolbox_entry_stock_label = "Game";
inline const char *toolbox_entry_label = TOOLBOX_TITLE;
inline const char *debug_settings_stock_label = "Debug Settings";
inline const char *toolbox_entry_xml = debug_settings_game_xml;

inline const char *react_modules_dll = "ReactNative.Modules.Vsh.dll";
inline const char *info_module_namespace = "ReactNative.Modules.Vsh.System";
inline const char *info_module = "InfoModule";
inline const char *sw_version_sync = "GetSystemSoftwareVersionSync";

inline const char *appsystem_dll = "Sce.Vsh.ShellUI.AppSystem.dll";
inline const char *uilib_dll = "/system_ex/common_ex/lib/Sce.Vsh.UILib.dll";
inline const char *mscorlib_dll = "mscorlib.dll";
inline const char *reactpui_dll = "ReactNative.PUI.dll";
inline const char *core_dll = "Sce.PlayStation.Core.dll";
inline const char *capture_menu_dll = "Sce.Vsh.ShellUI.CaptureMenu.dll";
inline const char *legacy_dec = "Sce.Vsh.ShellUI.Legacy.dll";

inline const char *UI3_dec = "Sce.Vsh.ShellUI.Settings.CoreUI3";
inline const char *uilib = "Sce.Vsh.UILib";
inline const char *security_namespace = "ReactNative.PlayStation.Security";

inline const char *bundle_decryptor = "JavaScriptBundleDecryptor";
inline const char *decrypt_method = "Decrypt";
inline const char *onpressed_method = "OnPressed";
inline const char *boot_helper = "BootHelper";
inline const char *boot_method = "Boot";
inline const char *oncreating_method = "OnCreating";
#endif

inline MonoImage *AppSystem_img = nullptr;
inline MonoImage *pui_img = nullptr;
