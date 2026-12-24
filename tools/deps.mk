# Copyright (C) 2026 ItsJokerZz
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the
# Free Software Foundation; either version 3, or (at your option) any
# later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; see the file COPYING. If not, see
# <http://www.gnu.org/licenses/>.

DEPS_MK_DIR := $(dir $(lastword $(MAKEFILE_LIST)))
DEPS_DIR ?= $(abspath $(DEPS_MK_DIR)../assets/deps)

PTRACE_DIR ?= $(DEPS_DIR)/lib-ptrace
JSON_DIR ?= $(DEPS_DIR)/json
TINYXML2_DIR ?= $(DEPS_DIR)/tinyxml2
XZ_DIR ?= $(DEPS_DIR)/xz-embedded
MINHOOK_DIR ?= $(DEPS_DIR)/minhook
TINYAES_DIR ?= $(DEPS_DIR)/tiny-aes
ELFLDR_DIR ?= $(DEPS_DIR)/elfldr
KSTUFF_DIR ?= $(DEPS_DIR)/ps4-kstuff
NINES_DIR ?= $(DEPS_DIR)/NineS

ifeq ($(PLATFORM),PS4)
    ELFLDR_PLATFORM := ps4
else
    ELFLDR_PLATFORM := ps5
endif

ELFLDR_INC := $(ELFLDR_DIR)/headers

HDE_DIR := $(MINHOOK_DIR)/src/hde

XZ_CONFIG := $(XZ_DIR)/userspace
XZ_SRC := $(XZ_DIR)/linux/lib/xz
XZ_INC := $(XZ_DIR)/linux/include/linux $(XZ_SRC) $(XZ_CONFIG)

DEPS_REQUIRED := $(PTRACE_DIR)/headers/ptrace.h $(JSON_DIR)/json.h $(TINYXML2_DIR)/tinyxml2.h $(XZ_SRC)/xz_private.h $(XZ_CONFIG)/xz_config.h $(HDE_DIR)/hde64.c $(TINYAES_DIR)/aes.c $(ELFLDR_DIR)/source/shared/elfldr.c $(ELFLDR_DIR)/source/shared/mem.c $(ELFLDR_DIR)/source/$(ELFLDR_PLATFORM)/elfldr.c $(NINES_DIR)/headers/nineS.hpp
ifeq ($(PLATFORM),PS4)
    DEPS_REQUIRED += $(KSTUFF_DIR)/Makefile
endif
DEPS_MISSING := $(filter-out $(wildcard $(DEPS_REQUIRED)),$(DEPS_REQUIRED))

ifneq ($(DEPS_MISSING),)
    $(error Missing $(DEPS_MISSING); run tools/prerequisites.sh deps or set PTRACE_DIR)
endif

PTRACE_INC := $(PTRACE_DIR)/headers
DEPS_INC := $(PTRACE_INC) $(JSON_DIR) $(TINYXML2_DIR) $(HDE_DIR) $(TINYAES_DIR) $(ELFLDR_INC) $(NINES_DIR)/headers
AES_FLAGS := -DCBC=1 -DECB=0 -DCTR=0 -DAES256=1

comma := ,
KERNEL_RW_SYMBOLS := kernel_copyin kernel_copyout kernel_dynlib_dlsym kernel_dynlib_entry_addr kernel_dynlib_find_handle kernel_dynlib_fini_addr kernel_dynlib_handle kernel_dynlib_init_addr kernel_dynlib_mapbase_addr kernel_dynlib_obj kernel_dynlib_path kernel_dynlib_resolve kernel_get_proc kernel_get_proc_file kernel_get_proc_filedesc kernel_get_proc_jaildir kernel_get_proc_rootdir kernel_get_proc_thread kernel_get_proc_ucred kernel_get_qaflags kernel_get_root_vnode kernel_get_ucred_attrs kernel_get_ucred_authid kernel_get_ucred_caps kernel_get_ucred_prison kernel_get_ucred_rgid kernel_get_ucred_ruid kernel_get_ucred_svgid kernel_get_ucred_svuid kernel_get_ucred_uid kernel_get_vmem_entry kernel_get_vmem_protection kernel_getchar kernel_getint kernel_getlong kernel_getshort kernel_iommu_copyin kernel_iommu_setchar kernel_iommu_setint kernel_iommu_setlong kernel_iommu_setshort kernel_mprotect kernel_overlap_sockets kernel_proc_copyin kernel_proc_copyout kernel_proc_getchar kernel_proc_getint kernel_proc_getlong kernel_proc_getpaddr kernel_proc_getshort kernel_proc_setchar kernel_proc_setint kernel_proc_setlong kernel_proc_setshort kernel_set_proc_jaildir kernel_set_proc_rootdir kernel_set_qaflags kernel_set_ucred_attrs kernel_set_ucred_authid kernel_set_ucred_caps kernel_set_ucred_prison kernel_set_ucred_rgid kernel_set_ucred_ruid kernel_set_ucred_svgid kernel_set_ucred_svuid kernel_set_ucred_uid kernel_set_vmem_protection kernel_setchar kernel_setint kernel_setlong kernel_setshort mdbg_copyin mdbg_copyout mdbg_getchar mdbg_getint mdbg_getlong mdbg_getshort mdbg_setchar mdbg_setint mdbg_setlong mdbg_setshort
KERNEL_RW_WRAP := -Wl$(comma)-u$(comma)__wrap_kernel_copyin $(addprefix -Wl$(comma)--wrap=,$(KERNEL_RW_SYMBOLS))
