BUILD ?= build
NASM ?= nasm
QEMU ?= qemu-system-i386
PYTHON ?= python3

ifneq ($(shell command -v i686-elf-gcc 2>/dev/null),)
CC := i686-elf-gcc
LD := i686-elf-ld
OBJCOPY := i686-elf-objcopy
else
ifeq ($(shell uname -s),Darwin)
$(error missing cross compiler: brew install i686-elf-gcc i686-elf-binutils nasm qemu)
endif
CC := gcc -m32
LD := ld -m elf_i386
OBJCOPY := objcopy
endif

LD_NOWARN := $(shell $(LD) --help 2>/dev/null | grep -q -- --no-warn-rwx-segments && echo --no-warn-rwx-segments)
LDFLAGS := -nostdlib -z noexecstack $(LD_NOWARN)

CFLAGS := -std=gnu11 -ffreestanding -fno-pie -fno-stack-protector -fno-builtin \
	-fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns \
	-fcf-protection=none -mno-sse -mno-sse2 -mno-mmx -Wa,--noexecstack \
	-Wall -Wextra -Wno-format -Werror=implicit-function-declaration -O2 -g -Ikernel $(EXTRA_CFLAGS)

USER_CFLAGS := -std=gnu11 -ffreestanding -fno-pie -fno-stack-protector -fno-builtin \
	-fno-asynchronous-unwind-tables -fcf-protection=none -mno-sse -mno-sse2 -mno-mmx \
	-Wa,--noexecstack -Wall -Wextra -O2 -Ikernel -Iuser

LIBGCC := $(shell $(CC) -print-libgcc-file-name)

USER_PROGS := hello crasher spinner sleeper memhog badcall spawner counter hog echo writer reader lister forker pidshow
USER_OBJ := $(USER_PROGS:%=$(BUILD)/user/%.o) $(BUILD)/user/ulib.o
USER_BIN_OBJ := $(USER_PROGS:%=$(BUILD)/user/%.bin.o)

IMAGES := base tiny
IMAGE_BIN_OBJ := $(IMAGES:%=$(BUILD)/images/%.bxi.o)

KERNEL_C := $(shell find kernel -name '*.c' | sort)
KERNEL_ASM := $(shell find kernel -name '*.asm' | sort)
KERNEL_OBJ := $(KERNEL_C:%.c=$(BUILD)/%.o) $(KERNEL_ASM:%.asm=$(BUILD)/%.asm.o)

KERNEL_MAX := 458752
STAGE2_MAX := 4096
IMAGE_KB := 1024

QEMU_FLAGS := -drive format=raw,file=$(BUILD)/boxos.img -m 64M -no-reboot \
	-device isa-debug-exit,iobase=0xf4,iosize=0x04

.PHONY: all test e2e run run-gui stop check-tools clean
.SECONDARY:

all: $(BUILD)/boxos.img

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/%.asm.o: %.asm
	@mkdir -p $(dir $@)
	$(NASM) -f elf32 -g -F dwarf $< -o $@

$(BUILD)/user/%.o: user/%.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/user/%.elf: $(BUILD)/user/%.o $(BUILD)/user/ulib.o user/linker.ld
	$(LD) $(LDFLAGS) -T user/linker.ld -o $@ $< $(BUILD)/user/ulib.o

$(BUILD)/user/%.bin: $(BUILD)/user/%.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/user/%.bin.o: $(BUILD)/user/%.bin
	cd $(BUILD)/user && $(OBJCOPY) -I binary -O elf32-i386 -B i386 $*.bin $*.bin.o

$(BUILD)/images/base.bxi: tools/mkimage.py $(shell find images/base -type f) \
		$(USER_PROGS:%=$(BUILD)/user/%.bin)
	@mkdir -p $(dir $@)
	$(PYTHON) tools/mkimage.py --dir images/base --mkdir home --mkdir tmp \
		$(foreach p,$(USER_PROGS),--add bin/$(p)=$(BUILD)/user/$(p).bin) -o $@

$(BUILD)/images/tiny.bxi: tools/mkimage.py $(shell find images/tiny -type f)
	@mkdir -p $(dir $@)
	$(PYTHON) tools/mkimage.py --dir images/tiny -o $@

$(BUILD)/images/%.bxi.o: $(BUILD)/images/%.bxi
	cd $(BUILD)/images && $(OBJCOPY) -I binary -O elf32-i386 -B i386 $*.bxi $*.bxi.o

$(BUILD)/kernel.elf: $(KERNEL_OBJ) $(USER_BIN_OBJ) $(IMAGE_BIN_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) -T kernel/linker.ld -o $@ $(KERNEL_OBJ) $(USER_BIN_OBJ) $(IMAGE_BIN_OBJ) $(LIBGCC)

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/boot.bin: boot/boot.asm
	@mkdir -p $(dir $@)
	$(NASM) -f bin $< -o $@

$(BUILD)/stage2.bin: boot/stage2.asm
	@mkdir -p $(dir $@)
	$(NASM) -f bin $< -o $@

$(BUILD)/boxos.img: $(BUILD)/boot.bin $(BUILD)/stage2.bin $(BUILD)/kernel.bin
	@ks=$$(wc -c < $(BUILD)/kernel.bin | tr -d ' '); \
	 if [ $$ks -gt $(KERNEL_MAX) ]; then echo "kernel is $$ks bytes, limit $(KERNEL_MAX)"; exit 1; fi; \
	 ss=$$(wc -c < $(BUILD)/stage2.bin | tr -d ' '); \
	 if [ $$ss -gt $(STAGE2_MAX) ]; then echo "stage2 is $$ss bytes, limit $(STAGE2_MAX)"; exit 1; fi
	dd if=/dev/zero of=$@ bs=1024 count=$(IMAGE_KB) 2>/dev/null
	dd if=$(BUILD)/boot.bin of=$@ conv=notrunc 2>/dev/null
	dd if=$(BUILD)/stage2.bin of=$@ bs=512 seek=1 conv=notrunc 2>/dev/null
	dd if=$(BUILD)/kernel.bin of=$@ bs=512 seek=9 conv=notrunc 2>/dev/null

run: $(BUILD)/boxos.img
	@echo "type 'help' at the prompt; 'halt' quits QEMU (or Ctrl-A then X)"
	$(QEMU) $(QEMU_FLAGS) -nographic

run-gui: $(BUILD)/boxos.img
	$(QEMU) $(QEMU_FLAGS) -serial stdio

stop:
	-pkill -f qemu-system-i386

test:
	$(MAKE) BUILD=build/test EXTRA_CFLAGS=-DBOX_SELFTEST build/test/boxos.img
	$(PYTHON) tools/qemu_test.py --image build/test/boxos.img --exit-code 1 \
		--expect "SELFTEST PASSED" --timeout 120

e2e: $(BUILD)/boxos.img
	$(PYTHON) tools/qemu_test.py --image $(BUILD)/boxos.img \
		--expect "boxos 0.1.0" --expect "boot complete" --timeout 30
	$(PYTHON) tools/qemu_test.py --image $(BUILD)/boxos.img --input tests/e2e/session1.in \
		--exit-code 1 --timeout 90 \
		--expect "hello from a container" --expect "[box 1] exit status 0" \
		--expect "counter 1: 4" --expect "committed snap1" --expect "reader: no note" \
		--expect "system halted"
	$(PYTHON) tools/qemu_test.py --image $(BUILD)/boxos.img --input tests/e2e/session2.in \
		--exit-code 1 --timeout 90 \
		--expect "[box 1] exit status 2" --expect "forker: spawned 2" \
		--expect "[box 3] killed: cpu quota exceeded" --expect "wrote 15 bytes" \
		--expect "A /data/note.txt" --expect "system halted"

check-tools:
	@$(CC) --version | head -n 1
	@$(NASM) -v
	@$(QEMU) --version | head -n 1
	@$(PYTHON) --version

clean:
	rm -rf build

-include $(KERNEL_OBJ:.o=.d) $(USER_OBJ:.o=.d)
