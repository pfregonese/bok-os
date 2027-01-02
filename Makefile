# Bok OS build.
#
# Requires: gcc-arm-none-eabi, gdb-multiarch, openocd, cmake (openocd/cmake not used by
# this Makefile directly yet, but needed by tools/ later). See docs/TOOLCHAIN.md.

TARGET    := bokos
BUILD_DIR := build

CROSS   := arm-none-eabi
CC      := $(CROSS)-gcc
OBJCOPY := $(CROSS)-objcopy
SIZE    := $(CROSS)-size
GDB     := gdb-multiarch

CMSIS_INC := vendor/cmsis-wb/Include vendor/cmsis-core/CMSIS/Core/Include
FATFS_INC := vendor/fatfs/source

CPU_FLAGS := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard

# The scheduler doesn't save FPU registers, so make using one a compile error.
NO_FPU := -mgeneral-regs-only
VERSION := $(shell git describe --always --dirty 2>/dev/null || echo dev)

CFLAGS := $(CPU_FLAGS) $(NO_FPU) -std=c11 -Wall -Wextra -Werror \
          -ffreestanding -fno-common -ffunction-sections -fdata-sections \
          -Iinclude $(addprefix -I,$(CMSIS_INC)) -I$(FATFS_INC) -MMD -MP

# ff.c is vendored, third-party code -- held to its own project's standards, not ours.
# Bok OS's own code (CFLAGS above) keeps -Wall -Wextra -Werror; this is deliberately
# more lenient rather than disabling warnings-as-errors project-wide to accommodate code
# we didn't write.
VENDOR_CFLAGS := $(CPU_FLAGS) $(NO_FPU) -std=c11 \
                  -ffreestanding -fno-common -ffunction-sections -fdata-sections \
                  -Iinclude -I$(FATFS_INC) -MMD -MP

ASFLAGS := $(CPU_FLAGS)

LDFLAGS := $(CPU_FLAGS) -T boot/linker.ld -nostdlib -Wl,--gc-sections \
           -Wl,-Map=$(BUILD_DIR)/$(TARGET).map

# -nostdlib excludes libc (newlib) -- never wanted that. -lgcc brings back libgcc
# specifically: compiler support routines (64-bit division, etc.) for operations the
# Cortex-M4 has no native instruction for, appropriate for any freestanding target, not
# part of "the C library" in the sense -nostdlib is actually trying to avoid. First
# needed once FatFs's exFAT support (include/ffconf.h) pulled in a 64-bit divide
# (FR_NO_FILESYSTEM on a real card turned out to mean "it's exFAT, which wasn't
# supported yet" -- see docs/HARDWARE.md). Kept as a separate variable, used AFTER the
# object files in the link rule below -- ld only pulls symbols a library hasn't seen a
# reference to yet, so -lgcc ahead of the objects that actually need it is a silent
# no-op, not an error, which is what happened the first time this was just folded into
# LDFLAGS (which precedes $(OBJS) in the link command).
LDLIBS := -lgcc

DRIVERS_C := buttons clock gpio systick usart spi spi1 i2c light battery rtc display sdcard \
             diskio storage cc1101 ir nfc input notify heap task sys libc_shim main
# No hardware access in these, so they also build on a computer (tools/sim).
UI_C := canvas text ui str settings ir_decode hen splash app_home app_menu app_radio app_ir \
        app_files app_clock app_games app_settings
SRCS_C := $(DRIVERS_C:%=kernel/%.c) $(UI_C:%=kernel/%.c)
VENDOR_SRCS_C := vendor/fatfs/source/ff.c vendor/fatfs/source/ffunicode.c
SRCS_S := boot/startup_stm32wb55.s

OBJS := $(addprefix $(BUILD_DIR)/,$(SRCS_C:.c=.o)) $(addprefix $(BUILD_DIR)/,$(VENDOR_SRCS_C:.c=.o)) $(addprefix $(BUILD_DIR)/,$(SRCS_S:.s=.o))
DEPS := $(OBJS:.o=.d)

# Drawing code is optimized for frame rate. The drivers stay at the level they were confirmed
# on real hardware with.
$(UI_C:%=$(BUILD_DIR)/kernel/%.o): CFLAGS += -O2
$(BUILD_DIR)/kernel/app_settings.o: CFLAGS += -DBOKOS_VERSION='"$(VERSION)"'

.PHONY: all clean size backup flash

all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).bin $(BUILD_DIR)/$(TARGET).hex size

$(BUILD_DIR)/vendor/%.o: vendor/%.c
	@mkdir -p $(dir $@)
	$(CC) $(VENDOR_CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.s
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJS)
	$(CC) $(LDFLAGS) $(OBJS) $(LDLIBS) -o $@

$(BUILD_DIR)/$(TARGET).bin: $(BUILD_DIR)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(BUILD_DIR)/$(TARGET).hex: $(BUILD_DIR)/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

size: $(BUILD_DIR)/$(TARGET).elf
	$(SIZE) $<

clean:
	rm -rf $(BUILD_DIR)

# USB DFU path (no SWD probe needed) -- see docs/TOOLCHAIN.md for how to enter DFU mode
# and why reading flash back is safe here (RDP level 0, confirmed from the official
# firmware's own option-bytes config). ALWAYS run `make backup` before the first `make
# flash` on a given device.
# 880640 bytes, not the full 1 MB: reading past 0x080D7000 (the Bluetooth core's area) fails.
backup:
	mkdir -p backups
	dfu-util -a 0 -s 0x08000000:880640 -U backups/stock_firmware.bin

flash: $(BUILD_DIR)/$(TARGET).bin
	dfu-util -a 0 -s 0x08000000:leave -D $(BUILD_DIR)/$(TARGET).bin

# The real UI code running on this computer: see tools/sim/sim.c.
SIM := $(BUILD_DIR)/sim
sim: $(SIM)
$(SIM): tools/sim/sim.c $(UI_C:%=kernel/%.c) $(wildcard include/*.h)
	@mkdir -p $(BUILD_DIR)
	cc -std=gnu11 -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all \
	  -iquote include tools/sim/sim.c $(UI_C:%=kernel/%.c) -o $@
.PHONY: sim

# The same UI code as WebAssembly, for the playable Flipper on the website: see tools/web.
# Needs a clang with the wasm32 target, plus wasm-ld (brew install lld).
WEB_SRCS := tools/web/web.c kernel/input.c kernel/libc_shim.c $(UI_C:%=kernel/%.c)
web: site/bokos.wasm
site/bokos.wasm: $(WEB_SRCS) $(wildcard include/*.h)
	clang --target=wasm32 -std=gnu11 -O2 -Wall -Wextra -ffreestanding -fno-builtin -nostdlib \
	  -Iinclude -DBOKOS_VERSION='"web"' -Wl,--no-entry -Wl,-z,stack-size=65536 -Wl,--strip-all \
	  $(WEB_SRCS) -o $@

# The device's lettering as a web font. Needs: pip install fonttools brotli
webfont:
	@mkdir -p $(BUILD_DIR)
	cc -iquote include tools/web/dump_font.c kernel/text.c kernel/canvas.c -o $(BUILD_DIR)/dump_font
	$(BUILD_DIR)/dump_font > $(BUILD_DIR)/font.txt
	python3 tools/web/make_font.py $(BUILD_DIR)/font.txt site/fonts/bok-pixel.woff2
.PHONY: web webfont

-include $(DEPS)
