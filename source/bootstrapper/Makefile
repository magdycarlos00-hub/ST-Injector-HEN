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

NAME         := bootstrapper

OUT          := ../../output/$(PLATFORM)
OBJ          := $(OUT)/obj/$(NAME)
BIN          := $(OUT)/bin
GEN          := $(OUT)/generated

ASSETS       := ../../assets/$(PLATFORM)
ASSET_OBJ    := $(ASSETS)/objects
IMAGES       := assets/images

OUT_ELF      := $(BIN)/$(NAME).elf
NEXHEN_ELF   := $(OUT)/nexHEN.elf

COMMONLIB    := $(OUT)/lib/libcommon.a
PTRACELIB    := $(OUT)/lib/libptrace.a

SRC          := source
HDR          := headers
SHAREDINC    := ../common/headers

ifeq ($(PLATFORM),PS4)

STUB         := ../PS4/bootstrapper
KSTUFFLIB    := $(OUT)/lib/libkstuff.a
PAYLOAD      := $(OUT)/payload.bin

ASSET_FILES  := daemon.elf shellui.elf binldr.elf elfldr-ps4.bin elfldr-ps4.elf ftpsrv.elf klogsrv.elf websrv.elf shsrv.elf rpcsrv.elf gdbsrv.elf
IMAGE_FILES  :=
BLOB_OBJCOPY := $(OBJCOPY)

INCFLAGS     := -I$(SHAREDINC) $(addprefix -I,$(DEPS_INC)) -I$(KSTUFF_DIR)/headers -I$(GEN)
FLAGS        := -fPIC -Oz $(if $(DEBUG),-g) -Wall -Werror -mstackrealign -ffunction-sections -fdata-sections $(INCFLAGS) -MMD -MP
CXXFLAGS     := $(FLAGS) -std=c++2b -fno-exceptions -fno-rtti
LIBS         := -Wl,--start-group $(COMMONLIB) $(KSTUFFLIB) $(PTRACELIB) -Wl,--end-group -lkernel_sys -lpthread -lSceSystemService -lSceUserService
LINK_DEPS    := $(COMMONLIB) $(PTRACELIB) $(KSTUFFLIB)

STUB_CFLAGS  := -fPIC -Oz -mstackrealign -ffunction-sections -fdata-sections
CLEAN_EXTRA  := $(PAYLOAD)

else

ASSET_FILES  := daemon.elf shellui.elf elfldr-ps5.elf ftpsrv.elf klogsrv.elf websrv.elf shsrv.elf rpcsrv.elf gdbsrv.elf kstuff-ng.elf
IMAGE_FILES  := logo_sicon.png
BLOB_OBJCOPY := objcopy

INCFLAGS     := -I$(SHAREDINC) $(addprefix -I,$(DEPS_INC))
FLAGS        := -Oz $(if $(DEBUG),-g) -Wall -Werror -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti $(INCFLAGS) -MMD -MP
CXXFLAGS     := $(FLAGS) -std=c++2b
LIBS         := -Wl,--gc-sections $(COMMONLIB) $(PTRACELIB) -lkernel_sys -lSceNotification -lSceSystemService -lSceSysCore -lSceUserService $(KERNEL_RW_WRAP)
LINK_DEPS    := $(COMMONLIB) $(PTRACELIB)

STUB_CFLAGS  := -Oz -ffunction-sections -fdata-sections
CLEAN_EXTRA  := $(ASSET_OBJ)

endif

ICON_DIR     := $(IMAGES)/icons
ICON_PACKER  := ../../tools/pack_icons.py
ICON_PACK    := $(GEN)/icons.pack
ICON_SRCS    := $(wildcard $(ICON_DIR)/*.png)

ASSET_SRCS   := $(addprefix $(ASSETS)/,$(ASSET_FILES)) $(addprefix $(IMAGES)/,$(IMAGE_FILES)) $(ICON_PACK)
ASSET_OBJS   := $(foreach src,$(ASSET_SRCS),$(ASSET_OBJ)/$(notdir $(src)).o)

OBJS         := $(OBJ)/main.o $(ASSET_OBJS)

XZ_PACKER    := ../../tools/pack_xz.py
XZ_HEADER    := $(HDR)/xz_unpack.h

ELF_STUB_OBJ := $(OBJ)/stub-elf
ELF_XZ       := $(GEN)/nexHEN.elf.xz
ELF_SIZE     := $(GEN)/unpacked_size.h
ELF_BLOB     := $(ELF_STUB_OBJ)/nexHEN.elf.xz.o
ELF_STUB_FLAGS := $(STUB_CFLAGS) -std=c11 -DXZ_DEC_SINGLE -DXZ_DEC_X86 $(addprefix -I,$(XZ_INC)) -I$(GEN) -I$(HDR) -I$(SHAREDINC)
ELF_STUB_OBJS  := $(ELF_STUB_OBJ)/bootstrap_elf_xz.o $(addprefix $(ELF_STUB_OBJ)/,xz_crc32.o xz_dec_stream.o xz_dec_lzma2.o xz_dec_bcj.o) $(ELF_BLOB)
ELF_STUB_DEPS :=

ifeq ($(PLATFORM),PS4)
LOADER_ELF   := $(ASSETS)/elfldr-ps4.elf
LOADER_XZ    := $(GEN)/elfldr.elf.xz
LOADER_SIZE  := $(GEN)/loader_size.h
LOADER_BLOB  := $(ELF_STUB_OBJ)/elfldr.elf.xz.o
ELF_STUB_OBJS += $(LOADER_BLOB)
ELF_STUB_DEPS := $(LOADER_SIZE)
endif

.PHONY: all clean master

$(ICON_PACK): $(ICON_SRCS) $(ICON_PACKER)
	@mkdir -p $(dir $@)
	python3 $(ICON_PACKER) $(ICON_DIR) $@

define embed_asset
$(ASSET_OBJ)/$(notdir $(1)).o: $(1)
	@mkdir -p $(ASSET_OBJ)
	cd $(dir $(1)) && $(BLOB_OBJCOPY) -I binary -O elf64-x86-64 -B i386:x86-64 $(notdir $(1)) $$(abspath $$@)
endef

$(foreach src,$(ASSET_SRCS),$(eval $(call embed_asset,$(src))))

$(OBJ)/main.o: $(SRC)/main.cpp
	@mkdir -p $(OBJ)
	$(CXX) $(CXXFLAGS) -MT $@ -c $< -o $@

-include $(OBJ)/main.d

$(OUT_ELF): $(OBJS) $(LINK_DEPS)
	@mkdir -p $(BIN)
	$(CXX) $(OBJS) $(LIBS) -o $@
	$(STRIP) --strip-unneeded --strip-debug $@

$(ELF_XZ) $(ELF_SIZE) &: $(OUT_ELF) $(XZ_PACKER)
	@mkdir -p $(GEN)
	python3 $(XZ_PACKER) --raw $(OUT_ELF) $(ELF_XZ) $(ELF_SIZE)

$(ELF_BLOB): $(ELF_XZ)
	@mkdir -p $(ELF_STUB_OBJ)
	cd $(GEN) && $(BLOB_OBJCOPY) -I binary -O elf64-x86-64 -B i386:x86-64 nexHEN.elf.xz $(abspath $@)

ifeq ($(PLATFORM),PS4)
$(LOADER_XZ) $(LOADER_SIZE) &: $(LOADER_ELF) $(XZ_PACKER)
	@mkdir -p $(GEN)
	python3 $(XZ_PACKER) --raw $(LOADER_ELF) $(LOADER_XZ) $(LOADER_SIZE) UNPACKED_LOADER_SIZE

$(LOADER_BLOB): $(LOADER_XZ)
	@mkdir -p $(ELF_STUB_OBJ)
	cd $(GEN) && $(BLOB_OBJCOPY) -I binary -O elf64-x86-64 -B i386:x86-64 elfldr.elf.xz $(abspath $@)
endif

HEN_VERSION = $(shell sed -n 's/^\#define VERSION_NAME "\([^"]*\)"/\1/p' ../common/source/version.cpp)
HEN_BUILD = $(shell sed -n 's/^\#define $(PLATFORM)_BUILD "\([0-9]*\)"/\1/p' ../common/source/version.cpp)

$(ELF_STUB_OBJ)/bootstrap_elf_xz.o: $(SRC)/bootstrap_elf_xz.c ../common/source/version.cpp $(XZ_HEADER) $(HDR)/elf_exec.h $(ELF_SIZE) $(ELF_STUB_DEPS) $(SHAREDINC)/globals.h $(SHAREDINC)/payload.h $(XZ_CONFIG)/xz_config.h
	@mkdir -p $(ELF_STUB_OBJ)
	$(CC) $(ELF_STUB_FLAGS) -DHEN_VERSION='"$(HEN_VERSION)"' -DHEN_BUILD='"$(HEN_BUILD)"' -Wall -Werror -c $< -o $@

$(ELF_STUB_OBJ)/%.o: $(XZ_SRC)/%.c $(XZ_CONFIG)/xz_config.h
	@mkdir -p $(ELF_STUB_OBJ)
	$(CC) $(ELF_STUB_FLAGS) -c $< -o $@

$(NEXHEN_ELF): $(ELF_STUB_OBJS)
	$(CC) -Wl,--gc-sections $(ELF_STUB_OBJS) -o $@
	$(STRIP) --strip-unneeded --strip-debug $@
	@echo "Build successful: $@ (compressed)"

clean:
	rm -rf $(OBJ) $(GEN) $(OUT_ELF) $(NEXHEN_ELF) $(CLEAN_EXTRA)

master:
	@$(MAKE) clean
	@$(MAKE) all

ifeq ($(PLATFORM),PS4)

BIN_STUB_OBJ := $(OBJ)/stub-bin
BIN_PACK     := $(GEN)/packed_elf.c
BIN_LOADER   := $(GEN)/packed_loader.c
BIN_FLAGS    := -fPIC -Oz -mstackrealign -ffreestanding -fno-builtin -fno-stack-protector -DXZ_DEC_SINGLE -DXZ_DEC_X86 $(addprefix -I,$(XZ_INC)) -I$(HDR) -I$(SHAREDINC)
BIN_OBJS     := $(BIN_STUB_OBJ)/bootstrap_bin_xz.o $(addprefix $(BIN_STUB_OBJ)/,xz_crc32.o xz_dec_stream.o xz_dec_lzma2.o xz_dec_bcj.o)

all: $(PAYLOAD) $(NEXHEN_ELF)

$(ASSETS)/ftpsrv.elf $(ASSETS)/klogsrv.elf $(ASSETS)/websrv.elf $(ASSETS)/shsrv.elf $(ASSETS)/rpcsrv.elf $(ASSETS)/gdbsrv.elf $(ASSETS)/binldr.elf $(ASSETS)/elfldr-ps4.bin $(ASSETS)/elfldr-ps4.elf &:
	bash ../../tools/prerequisites.sh ps4

$(BIN_PACK): $(OUT_ELF) $(XZ_PACKER)
	@mkdir -p $(GEN)
	python3 $(XZ_PACKER) $(OUT_ELF) $@

$(BIN_LOADER): $(LOADER_ELF) $(XZ_PACKER)
	@mkdir -p $(GEN)
	python3 $(XZ_PACKER) $(LOADER_ELF) $@ loader

$(BIN_STUB_OBJ)/bootstrap_bin_xz.o: $(STUB)/source/bootstrap_bin_xz.c ../common/source/version.cpp $(XZ_HEADER) $(HDR)/elf_exec.h $(BIN_PACK) $(BIN_LOADER) $(SHAREDINC)/globals.h $(XZ_CONFIG)/xz_config.h
	@mkdir -p $(BIN_STUB_OBJ)
	$(CC) $(BIN_FLAGS) -DHEN_VERSION='"$(HEN_VERSION)"' -DHEN_BUILD='"$(HEN_BUILD)"' -Wall -Werror -I$(GEN) -c $< -o $@

$(BIN_STUB_OBJ)/%.o: $(XZ_SRC)/%.c $(XZ_CONFIG)/xz_config.h
	@mkdir -p $(BIN_STUB_OBJ)
	$(CC) $(BIN_FLAGS) -c $< -o $@

$(PAYLOAD): $(BIN_OBJS) $(STUB)/source/bin_x86_64.x
	$(LD) -T $(STUB)/source/bin_x86_64.x -o $(BIN_STUB_OBJ)/payload.elf $(BIN_OBJS)
	$(LD) -T $(STUB)/source/bin_x86_64.x --section-start=.text=0x400000 -o $(BIN_STUB_OBJ)/payload-moved.elf $(BIN_OBJS)
	$(OBJCOPY) -O binary --only-section=.text $(BIN_STUB_OBJ)/payload.elf $@
	$(OBJCOPY) -O binary --only-section=.text $(BIN_STUB_OBJ)/payload-moved.elf $(BIN_STUB_OBJ)/payload-moved.bin
	cmp $@ $(BIN_STUB_OBJ)/payload-moved.bin
	@echo "Build successful: $@ (compressed)"

else

ELFS         := $(shell find $(ASSETS) -type f -name '*.elf')
STAMPS       := $(ELFS:$(ASSETS)/%=$(OBJ)/stamps/%.stripped)

.PHONY: strip-elves

all: $(NEXHEN_ELF)

$(ASSETS)/elfldr-ps5.elf $(ASSETS)/ftpsrv.elf $(ASSETS)/klogsrv.elf $(ASSETS)/websrv.elf $(ASSETS)/shsrv.elf $(ASSETS)/rpcsrv.elf $(ASSETS)/gdbsrv.elf $(ASSETS)/kstuff-ng.elf &:
	bash ../../tools/prerequisites.sh ps5

strip-elves: $(STAMPS)

$(OBJ)/stamps/%.stripped: $(ASSETS)/%
	@mkdir -p $(dir $@)
	@echo "Stripping $<"
	@$(STRIP) --strip-unneeded --strip-debug $<
	@touch $@

$(ASSET_OBJS): | strip-elves

endif
