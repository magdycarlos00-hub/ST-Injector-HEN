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

include ../../tools/deps.mk

ifeq ($(PLATFORM),PS4)

ifdef PS4_PAYLOAD_SDK
    include $(PS4_PAYLOAD_SDK)/toolchain/orbis.mk
else
    $(error PS4_PAYLOAD_SDK is undefined)
endif

OUT             := ../../output/PS4
PLATFORM_SRC    := ../PS4/common/source
PTRACE_PLATFORM := ps4
ARCH_FLAGS      := -fPIC -mstackrealign
C_STD           := -std=gnu11
CXX_EXTRA       := -fno-exceptions -fno-rtti
LIB_STRIP       := @:
BLOB_OBJCOPY    := $(OBJCOPY)
BLOB_FLAGS      := --rename-section .data=.rodata,alloc,load,readonly,data,contents

else ifeq ($(PLATFORM),PS5)

ifdef PS5_PAYLOAD_SDK
    include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else
    $(error PS5_PAYLOAD_SDK is undefined)
endif

OUT             := ../../output/PS5
PLATFORM_SRC    :=
PTRACE_PLATFORM := ps5
ARCH_FLAGS      :=
C_STD           := -std=c11
CXX_EXTRA       :=
LIB_STRIP       = $(STRIP) --strip-unneeded --strip-debug $@
BLOB_OBJCOPY    := objcopy
BLOB_FLAGS      :=

else
    $(error PLATFORM must be PS4 or PS5)
endif

.DEFAULT_GOAL := all

NAME       := common
OBJ        := $(OUT)/obj/$(NAME)
OUT_LIB    := $(OUT)/lib/libcommon.a
PTRACE_LIB := $(OUT)/lib/libptrace.a

INCFLAGS  := $(addprefix -I,$(shell find $(PLATFORM_SRC) . -type d) $(DEPS_INC))

BASEFLAGS  := -Oz $(if $(DEBUG),-g) -Wall -Werror $(ARCH_FLAGS) -ffunction-sections -fdata-sections $(INCFLAGS) -MMD -MP
CFLAGS     := $(BASEFLAGS) $(C_STD)
CXXFLAGS   := $(BASEFLAGS) -std=c++2b $(CXX_EXTRA)

PCH        := $(OBJ)/system_includes.h.pch
PCHFLAGS   := -include-pch $(PCH)

SHARED_C  := $(shell find . -name '*.c')
SHARED_CPP := $(shell find . -name '*.cpp')
PLATFORM_C   := $(if $(PLATFORM_SRC),$(shell find $(PLATFORM_SRC) -name '*.c'))
PLATFORM_CPP := $(if $(PLATFORM_SRC),$(shell find $(PLATFORM_SRC) -name '*.cpp'))

OBJECTS    := $(SHARED_C:./%=$(OBJ)/shared/%.o) $(SHARED_CPP:./%=$(OBJ)/shared/%.o)
OBJECTS    += $(PLATFORM_C:$(PLATFORM_SRC)/%=$(OBJ)/source/%.o) $(PLATFORM_CPP:$(PLATFORM_SRC)/%=$(OBJ)/source/%.o)

TINYXML2_OBJ := $(OBJ)/deps/tinyxml2.cpp.o
HDE64_OBJ    := $(OBJ)/deps/hde64.c.o
AES_OBJ      := $(OBJ)/deps/aes.c.o
OBJECTS      += $(TINYXML2_OBJ) $(HDE64_OBJ) $(AES_OBJ)

TEMPLATES    := $(wildcard assets/*.ini)
TEMPLATE_OBJ := $(TEMPLATES:assets/%=$(OBJ)/assets/%.o)
OBJECTS      += $(TEMPLATE_OBJ)

$(AES_OBJ): CFLAGS += $(AES_FLAGS)

ifeq ($(PLATFORM),PS4)
$(TINYXML2_OBJ): CXXFLAGS += -fno-threadsafe-statics
endif

ELFLDR_OBJ        := $(OBJ)/deps/elfldr.c.o
ELFLDR_SHARED_OBJ := $(OBJ)/deps/elfldr_shared.c.o
ELFLDR_MEM_OBJ    := $(OBJ)/deps/elfldr_mem.c.o
OBJECTS           += $(ELFLDR_OBJ) $(ELFLDR_SHARED_OBJ) $(ELFLDR_MEM_OBJ)

NINES_SRC  := $(wildcard $(NINES_DIR)/source/*.cpp)
NINES_OBJ  := $(NINES_SRC:$(NINES_DIR)/source/%.cpp=$(OBJ)/deps/nineS/%.cpp.o)
OBJECTS    += $(NINES_OBJ)

.PHONY: all clean master FORCE

all: $(OUT_LIB) $(PTRACE_LIB)

FORCE:

$(PTRACE_LIB): FORCE
	$(MAKE) --no-print-directory -C $(PTRACE_DIR) PLATFORM=$(PTRACE_PLATFORM) OPT=-Oz BUILD_DIR=$(abspath $(OBJ))/ptrace
	@mkdir -p $(dir $@)
	@cmp -s $(OBJ)/ptrace/libptrace.a $@ || cp $(OBJ)/ptrace/libptrace.a $@

$(OUT_LIB): $(OBJECTS)
	@mkdir -p $(dir $@)
	@echo "Linking Library $@"
	rm -f $@
	$(AR) rcs $@ $^
	$(LIB_STRIP)

$(OBJ)/shared/%.c.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MT $@ -c $< -o $@

$(PCH): headers/system_includes.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MT $@ -c -x c++-header $< -o $@

$(OBJ)/shared/%.cpp.o: %.cpp $(PCH)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(PCHFLAGS) -MT $@ -c $< -o $@

ifneq ($(PLATFORM_SRC),)
$(OBJ)/source/%.c.o: $(PLATFORM_SRC)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MT $@ -c $< -o $@

$(OBJ)/source/%.cpp.o: $(PLATFORM_SRC)/%.cpp $(PCH)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(PCHFLAGS) -MT $@ -c $< -o $@
endif

$(OBJ)/assets/%.ini.o: assets/%.ini
	@mkdir -p $(dir $@)
	cd $(dir $<) && $(BLOB_OBJCOPY) -I binary -O elf64-x86-64 -B i386:x86-64 $(BLOB_FLAGS) $(notdir $<) $(abspath $@)

$(AES_OBJ): $(TINYAES_DIR)/aes.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MT $@ -c $< -o $@

$(HDE64_OBJ): $(HDE_DIR)/hde64.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MT $@ -c $< -o $@

$(TINYXML2_OBJ): $(TINYXML2_DIR)/tinyxml2.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MT $@ -c $< -o $@

$(OBJ)/deps/nineS/%.cpp.o: $(NINES_DIR)/source/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MT $@ -c $< -o $@

$(ELFLDR_OBJ): $(ELFLDR_DIR)/source/$(ELFLDR_PLATFORM)/elfldr.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MT $@ -c $< -o $@

$(ELFLDR_SHARED_OBJ): $(ELFLDR_DIR)/source/shared/elfldr.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MT $@ -c $< -o $@

$(ELFLDR_MEM_OBJ): $(ELFLDR_DIR)/source/shared/mem.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MT $@ -c $< -o $@

-include $(OBJECTS:.o=.d) $(PCH:.pch=.d)

clean:
	rm -rf $(OBJ) $(OUT_LIB) $(PTRACE_LIB)

master:
	@$(MAKE) clean
	@$(MAKE) all
