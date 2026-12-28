CC         := clang
LD         := lld-link
QEMU       := qemu-system-x86_64
PYTEST     ?= pytest

OVMF_CODE  ?= /usr/share/edk2/x64/OVMF_CODE.4m.fd
OVMF_VARS  ?= /usr/share/edk2/x64/OVMF_VARS.4m.fd

BUILD_DIR  := build
ESP_DIR    := $(BUILD_DIR)/esp
EFI_DIR    := $(ESP_DIR)/EFI/BOOT
EFI_BIN    := $(EFI_DIR)/BOOTX64.EFI
VARS_COPY  := $(BUILD_DIR)/OVMF_VARS.4m.fd

CFLAGS     := -target x86_64-pc-win32-coff -std=c11 -ffreestanding \
              -fno-stack-protector -fshort-wchar -mno-red-zone \
              -Wall -Wextra -Werror -Iinclude
LDFLAGS    := -subsystem:efi_application -entry:efi_main -nodefaultlib

OBJS       := $(BUILD_DIR)/serial.obj $(BUILD_DIR)/main.obj

.PHONY: all run debug test clean

all: $(EFI_BIN)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(EFI_DIR):
	mkdir -p $(EFI_DIR)

$(BUILD_DIR)/%.obj: src/%.c include/uefi.h include/serial.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(EFI_BIN): $(OBJS) | $(EFI_DIR)
	$(LD) $(LDFLAGS) -out:$@ $(OBJS)

$(VARS_COPY): $(OVMF_VARS) | $(BUILD_DIR)
	cp $(OVMF_VARS) $(VARS_COPY)

run: $(EFI_BIN) $(VARS_COPY)
	$(QEMU) -machine q35 -m 256M -display none -serial stdio -monitor none -no-reboot \
	  -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
	  -drive if=pflash,format=raw,file=$(VARS_COPY) \
	  -drive format=raw,snapshot=on,file=fat:$(ESP_DIR)

debug: $(EFI_BIN) $(VARS_COPY)
	$(QEMU) -machine q35 -m 256M -display none -serial stdio -monitor none -no-reboot -s -S \
	  -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
	  -drive if=pflash,format=raw,file=$(VARS_COPY) \
	  -drive format=raw,snapshot=on,file=fat:$(ESP_DIR)

test: $(EFI_BIN)
	$(PYTEST) -v

clean:
	rm -rf $(BUILD_DIR)
