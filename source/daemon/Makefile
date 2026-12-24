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
else ifeq ($(PLATFORM),PS5)
    ifdef PS5_PAYLOAD_SDK
        include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
    else
        $(error PS5_PAYLOAD_SDK is undefined)
    endif
else
    $(error PLATFORM must be PS4 or PS5)
endif

.DEFAULT_GOAL := all

NAME         := daemon

OUT          := ../../output/$(PLATFORM)
OBJ          := $(OUT)/obj/$(NAME)
BIN          := $(OUT)/bin
OUT_ELF      := $(BIN)/$(NAME).elf

ASSETS       := ../../assets/$(PLATFORM)
ASSET_OBJ    := $(ASSETS)/objects/$(NAME).elf.o

COMMONLIB    := $(OUT)/lib/libcommon.a
PTRACELIB    := $(OUT)/lib/libptrace.a

SHAREDINC    := ../common/headers
SHAREDDAEMON := ../daemon

WEB_SRC      := $(SHAREDDAEMON)/assets/index.html
WEB_OBJ      := $(OBJ)/index.html.o
CA_SRC       := $(SHAREDDAEMON)/assets/ca-roots.pem
CA_OBJ       := $(OBJ)/ca-roots.pem.o

INCFLAGS     := $(addprefix -I,$(shell find $(SHAREDDAEMON) -type d -name headers)) -I$(SHAREDINC) $(addprefix -I,$(DEPS_INC))

PCH          := $(OBJ)/system_includes.h.pch
PCHFLAGS     := -include-pch $(PCH)

SHARED_CPP   := $(shell find $(SHAREDDAEMON) -path '*/source/*' -name '*.cpp')
OBJS         := $(SHARED_CPP:$(SHAREDDAEMON)/%.cpp=$(OBJ)/shared/%.cpp.o)

ifeq ($(PLATFORM),PS4)

KSTUFFLIB    := $(OUT)/lib/libkstuff.a

BLOB_OBJCOPY := $(OBJCOPY)
BLOB_FLAGS   := --rename-section .data=.rodata,alloc,load,readonly,data,contents

INCFLAGS     += -I$(KSTUFF_DIR)/headers
BASEFLAGS    := -fPIC -Oz $(if $(DEBUG),-g) -Wall -Werror -mstackrealign -ffunction-sections -fdata-sections $(INCFLAGS) -MMD -MP
CFLAGS       := $(BASEFLAGS) -std=gnu11
CXXFLAGS     := $(BASEFLAGS) -std=c++2b -fno-exceptions -fno-rtti
LIBS         := -Wl,--start-group $(COMMONLIB) $(KSTUFFLIB) $(PTRACELIB) -Wl,--end-group -lkernel_sys -lpthread -lSceSystemService -lSceUserService -lSceSysmodule
LINK_DEPS    := $(COMMONLIB) $(PTRACELIB) $(KSTUFFLIB)

else

BLOB_OBJCOPY := objcopy
BLOB_FLAGS   :=

BASEFLAGS    := -Oz $(if $(DEBUG),-g) -Wall -Werror -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti $(INCFLAGS) -MMD -MP
CXXFLAGS     := $(BASEFLAGS) -std=c++2b
LIBS         := -Wl,--gc-sections $(COMMONLIB) $(PTRACELIB) -lkernel_sys -lSceNotification -lSceSystemService -lSceSysCore -lSceUserService -lSceSysmodule -lSceNetCtl -lSceNet $(KERNEL_RW_WRAP)
LINK_DEPS    := $(COMMONLIB) $(PTRACELIB)

endif

OBJS         += $(WEB_OBJ) $(CA_OBJ)

.PHONY: all clean master

all: $(ASSET_OBJ)

$(WEB_OBJ): $(WEB_SRC)
	@mkdir -p $(dir $@)
	cd $(dir $<) && $(BLOB_OBJCOPY) -I binary -O elf64-x86-64 -B i386:x86-64 $(BLOB_FLAGS) $(notdir $<) $(abspath $@)

$(CA_OBJ): $(CA_SRC)
	@mkdir -p $(dir $@)
	cd $(dir $<) && $(BLOB_OBJCOPY) -I binary -O elf64-x86-64 -B i386:x86-64 $(BLOB_FLAGS) $(notdir $<) $(abspath $@)

$(PCH): $(SHAREDINC)/system_includes.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MT $@ -c -x c++-header $< -o $@

$(OBJ)/shared/%.cpp.o: $(SHAREDDAEMON)/%.cpp $(PCH)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(PCHFLAGS) -c $< -o $@

$(OBJ)/shared/source/crypto.cpp.o: CXXFLAGS += $(AES_FLAGS)
$(OBJ)/shared/source/crypto.cpp.o: PCHFLAGS :=

-include $(OBJS:.o=.d) $(PCH:.pch=.d)

$(OUT_ELF): $(OBJS) $(LINK_DEPS)
	@mkdir -p $(BIN)
	$(CXX) $(OBJS) -o $@ $(LIBS)
	$(STRIP) --strip-unneeded --strip-debug $@

$(ASSETS)/$(NAME).elf: $(OUT_ELF)
	@mkdir -p $(ASSETS)
	cp $< $@

$(ASSET_OBJ): $(ASSETS)/$(NAME).elf
	@mkdir -p $(ASSETS)/objects
	cd $(ASSETS) && $(BLOB_OBJCOPY) -I binary -O elf64-x86-64 -B i386:x86-64 $(NAME).elf objects/$(NAME).elf.o

clean:
	rm -rf $(OBJ) $(OUT_ELF) $(ASSET_OBJ) $(ASSETS)/$(NAME).elf

master:
	@$(MAKE) clean
	@$(MAKE) all
