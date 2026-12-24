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

.DEFAULT_GOAL := all

NAME      := shellui
ELF       := $(NAME).elf

OUT       := ../../output/PS4

OBJ       := $(OUT)/obj/$(NAME)
BIN       := $(OUT)/bin

COMMONLIB := $(OUT)/lib/libcommon.a
PTRACELIB := $(OUT)/lib/libptrace.a

ASSETS    := ../../assets/PS4
OUT_ELF   := $(BIN)/$(ELF)
ASSET_OBJ := $(ASSETS)/objects/$(ELF).o

SHAREDINC := ../common/headers
SHAREDUI  := ../shellui
SHAREDHEADERS := $(shell find $(SHAREDUI) -type d -name headers)
COMMONLIBINC := $(DEPS_INC)

INCFLAGS  := $(addprefix -I,$(SHAREDHEADERS)) -I$(SHAREDINC) $(addprefix -I,$(COMMONLIBINC))

BASEFLAGS := -fPIC -Oz $(if $(DEBUG),-g) -Wall -Werror -mstackrealign -ffunction-sections -fdata-sections $(INCFLAGS) -MMD -MP

CFLAGS    := $(BASEFLAGS) -std=gnu11 -ffreestanding -fno-builtin
CXXFLAGS  := $(BASEFLAGS) -std=c++2b -fno-exceptions -fno-rtti -fno-threadsafe-statics

PCH       := $(OBJ)/system_includes.h.pch
PCHFLAGS  := -include-pch $(PCH)

LIBS      := -L$(PS4_SYSROOT)/lib -lmonosgen-2.0 -lc++ -lSceLibcInternal -lkernel_sys -lSceSystemService -lc
LDFLAGS   := -e shellui_entry -Bsymbolic --gc-sections

SOURCES   := $(shell find $(SHAREDUI) -path '*/source/*' -name '*.cpp')

OBJS      := $(SOURCES:$(SHAREDUI)/%.cpp=$(OBJ)/%.cpp.o)
DEPS      := $(OBJS:.o=.d)

.PHONY: all clean master

all: $(ASSET_OBJ)

$(OUT_ELF): $(OBJS) $(COMMONLIB) $(PTRACELIB)
	@mkdir -p $(BIN)
	$(LD) $(LDFLAGS) $(OBJS) $(COMMONLIB) $(PTRACELIB) $(LIBS) -o $@
	$(STRIP) --strip-unneeded --strip-debug $@

$(ASSETS)/$(ELF): $(OUT_ELF)
	@mkdir -p $(ASSETS)
	cp $< $@

$(ASSET_OBJ): $(ASSETS)/$(ELF)
	@mkdir -p $(ASSETS)/objects
	cd $(ASSETS) && $(OBJCOPY) -I binary -O elf64-x86-64 -B i386:x86-64 $(ELF) objects/$(ELF).o

$(PCH): $(SHAREDINC)/system_includes.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MT $@ -c -x c++-header $< -o $@

$(OBJ)/%.cpp.o: $(SHAREDUI)/%.cpp $(PCH)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(PCHFLAGS) -c $< -o $@

-include $(DEPS) $(PCH:.pch=.d)

clean:
	rm -rf $(OBJ) $(OUT_ELF) $(ASSET_OBJ) $(ASSETS)/$(ELF)

master:
	@$(MAKE) clean
	@$(MAKE) all

else ifeq ($(PLATFORM),PS5)

ifdef PS5_PAYLOAD_SDK
	include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else
	$(error PS5_PAYLOAD_SDK is undefined)
endif

NAME      := shellui
ELF       := $(NAME).elf

OUT       := ../../output/PS5

OBJ       := $(OUT)/obj/$(NAME)
BIN       := $(OUT)/bin

COMMONLIB := $(OUT)/lib/libcommon.a
PTRACELIB := $(OUT)/lib/libptrace.a

ASSETS    := ../../assets/PS5/objects
OUT_ELF   := $(BIN)/$(ELF)
ASSET_OBJ := $(ASSETS)/$(ELF).o

SHAREDINC := ../common/headers
SHAREDUI  := ../shellui
SHAREDHEADERS := $(shell find $(SHAREDUI) -type d -name headers)
COMMONLIBINC := $(DEPS_INC)

GENERATED := $(OBJ)/generated
PATCH_REV := $(GENERATED)/patch_rev.h
UIFILES   := $(sort $(shell find $(SHAREDUI) -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.js' -o -name '*.inc' \)))
UIREV     := $(shell cat $(UIFILES) | sha256sum | cut -c1-16)
UIREVLINE := \#define NEXHEN_PATCH_REV "$(UIREV)"

INCFLAGS  := $(addprefix -I,$(SHAREDHEADERS)) -I$(SHAREDINC) -I$(GENERATED) $(addprefix -I,$(COMMONLIBINC))

BASEFLAGS := -Oz $(if $(DEBUG),-g) -Wall -Werror -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti $(INCFLAGS) -MMD -MP

CFLAGS    := $(BASEFLAGS) -std=c11
CXXFLAGS  := $(BASEFLAGS) -std=c++2b

PCH       := $(OBJ)/system_includes.h.pch
PCHFLAGS  := -include-pch $(PCH)

LIBS      := $(COMMONLIB) $(PTRACELIB) -lkernel_sys -lSceNotification -lSceSystemService -lSceSysCore -lSceUserService -lmonosgen-2.0 -lSceNetCtl
LDFLAGS   := -Wl,--gc-sections $(LIBS) $(KERNEL_RW_WRAP)

SOURCES   := $(shell find $(SHAREDUI) -path '*/source/*' -name '*.cpp')

SCRIPTS   := $(shell find $(SHAREDUI) -path '*/scripts/*' -name '*.js')

OBJS      := $(SOURCES:$(SHAREDUI)/%.cpp=$(OBJ)/%.o) \
             $(SCRIPTS:$(SHAREDUI)/%.js=$(OBJ)/%.js.o)
DEPS      := $(OBJS:.o=.d)

.PHONY: all clean master

all: $(OUT_ELF) $(ASSET_OBJ)

$(OUT_ELF): $(OBJS) $(COMMONLIB) $(PTRACELIB)
	@mkdir -p $(BIN)
	$(CXX) $^ -o $@ $(LDFLAGS)
	$(STRIP) --strip-unneeded --strip-debug $@
	@mkdir -p ../../assets/PS5
	@cp $@ ../../assets/PS5/$(ELF)

$(ASSET_OBJ): $(OUT_ELF)
	@mkdir -p $(ASSETS)
	@cp $< $(ASSETS)/$(ELF)
	cd $(ASSETS) && \
	objcopy -I binary -O elf64-x86-64 -B i386:x86-64 $(ELF) $(ELF).o && \
	rm -f $(ELF)

$(PATCH_REV): FORCE
	@mkdir -p $(dir $@)
	@printf '%s\n' '$(UIREVLINE)' | cmp -s - $@ || printf '%s\n' '$(UIREVLINE)' > $@

FORCE:

$(PCH): $(SHAREDINC)/system_includes.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MT $@ -c -x c++-header $< -o $@

$(OBJ)/%.o: $(SHAREDUI)/%.cpp $(PCH) | $(PATCH_REV)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(PCHFLAGS) -c $< -o $@

$(OBJ)/%.js.o: $(SHAREDUI)/%.js
	@mkdir -p $(dir $@)
	cd $(dir $<) && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 $(notdir $<) $(abspath $@)

-include $(DEPS) $(PCH:.pch=.d)

clean:
	rm -rf $(OBJ) $(OUT_ELF) $(ASSET_OBJ)

master:
	@$(MAKE) clean
	@$(MAKE) all

else

$(error PLATFORM must be PS4 or PS5)

endif
