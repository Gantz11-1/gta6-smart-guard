CC ?= cc
CFLAGS ?= -O2
WARNINGS := -std=c11 -Wall -Wextra -Werror -Wpedantic
PYTHON ?= python3

BUILD := ../build
CACHE := ../.toolchain

SDK_RELEASE := v0.50
SDK_HASH := 2993a69e52fea04a32bf1753318fc60b3f918ab635bdf946870e7d1849557bb2
LOCAL_CC := $(CACHE)/ps5-payload-sdk/bin/prospero-clang
PS5_PAYLOAD_SDK ?= $(abspath $(CACHE)/ps5-payload-sdk)
PS5_CC := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
PS5_LD := $(PS5_PAYLOAD_SDK)/bin/ld.lld
PS5_OBJCOPY := $(PS5_PAYLOAD_SDK)/bin/llvm-objcopy
PS5_NM := $(PS5_PAYLOAD_SDK)/bin/llvm-nm
OBJDUMP ?= llvm-objdump
CAVE_CC := clang

CAVE_CFLAGS := -std=c11 -Oz -ffunction-sections -fdata-sections -Wall -Wextra -Werror \
               -I. -target x86_64-sie-ps5 -fPIC -fvisibility=hidden -ffreestanding \
               -fno-builtin -fno-stack-protector -fno-plt -fno-jump-tables \
               -mno-red-zone -mno-avx -msse2

CAVE_BLOB_HDR := $(BUILD)/guard_cave_blob.h
ELF := $(BUILD)/SmartGuard.elf

HEADERS := gta6_offsets.h guard_ipc.h guard_config.h guard_logic.h guard_natives.h ps5_injector.h

.PHONY: all sdk cave ps5 inspect test clean
.DELETE_ON_ERROR:

all: ps5

$(BUILD) $(CACHE):
	mkdir -p $@

$(CACHE)/sdk-$(SDK_RELEASE).zip: | $(CACHE)
	curl -fLsS --connect-timeout 10 --max-time 120 --retry 3 \
		https://github.com/ps5-payload-dev/sdk/releases/download/$(SDK_RELEASE)/ps5-payload-sdk.zip -o $@
	echo '$(SDK_HASH)  $@' | sha256sum -c -

$(LOCAL_CC): $(CACHE)/sdk-$(SDK_RELEASE).zip
	echo '$(SDK_HASH)  $<' | sha256sum -c -
	unzip -qo $< -d $(CACHE)
	touch $@

ifeq ($(abspath $(PS5_CC)),$(abspath $(LOCAL_CC)))
SDK_DEP := $(LOCAL_CC)
else
SDK_DEP := $(PS5_CC)
endif
sdk: $(SDK_DEP)

$(BUILD)/guard_cave.o: guard_cave.c guard_ipc.h gta6_offsets.h | $(BUILD)
	$(CAVE_CC) $(CAVE_CFLAGS) -c $< -o $@

$(BUILD)/guard_cave.elf: $(BUILD)/guard_cave.o scripts/cave.ld $(SDK_DEP)
	$(PS5_LD) -m elf_x86_64 --gc-sections -T scripts/cave.ld -e PadReadStateHook --no-undefined $< -o $@

$(BUILD)/guard_cave.bin: $(BUILD)/guard_cave.elf
	$(PS5_OBJCOPY) -O binary $< $@

$(CAVE_BLOB_HDR): $(BUILD)/guard_cave.bin $(BUILD)/guard_cave.elf scripts/bin2header.py
	$(PYTHON) scripts/bin2header.py $(BUILD)/guard_cave.bin $(BUILD)/guard_cave.elf $(PS5_NM) $(OBJDUMP) $@

cave: $(CAVE_BLOB_HDR)
ps5: $(ELF)

$(ELF): ps5_main.c ps5_injector.c guard_natives.c guard_logic.c guard_config.c $(HEADERS) $(CAVE_BLOB_HDR) $(SDK_DEP) Makefile | $(BUILD)
	$(PS5_CC) -std=gnu11 -Wall -Wextra -Werror -O2 -I. -I$(BUILD) \
		ps5_main.c ps5_injector.c guard_natives.c guard_logic.c guard_config.c -lm -o $@

inspect: $(ELF) $(BUILD)/guard_cave.elf
	file $(ELF)
	readelf -hW -lW $(ELF)
	readelf -rW $(BUILD)/guard_cave.elf
	ls -la $(BUILD)/guard_cave.bin $(ELF)

$(BUILD)/test_guard_logic: ../tests/test_guard_logic.c guard_logic.c guard_config.c ps5_injector.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -I. \
		../tests/test_guard_logic.c guard_logic.c guard_config.c ps5_injector.c -lm -o $@

test: $(BUILD)/test_guard_logic
	$(BUILD)/test_guard_logic

clean:
	$(RM) $(ELF) $(CAVE_BLOB_HDR) $(BUILD)/guard_cave.o $(BUILD)/guard_cave.elf $(BUILD)/guard_cave.bin $(BUILD)/test_guard_logic
