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

CFLAGS := $(CPU_FLAGS) -std=c11 -Wall -Wextra -Werror \
          -ffreestanding -fno-common -ffunction-sections -fdata-sections \
          -Iinclude $(addprefix -I,$(CMSIS_INC)) -I$(FATFS_INC) -MMD -MP

# ff.c is vendored, third-party code -- held to its own project's standards, not ours.
# Bok OS's own code (CFLAGS above) keeps -Wall -Wextra -Werror; this is deliberately
# more lenient rather than disabling warnings-as-errors project-wide to accommodate code
# we didn't write.
VENDOR_CFLAGS := $(CPU_FLAGS) -std=c11 \
                  -ffreestanding -fno-common -ffunction-sections -fdata-sections \
                  -Iinclude -I$(FATFS_INC) -MMD -MP

ASFLAGS := $(CPU_FLAGS)

LDFLAGS := $(CPU_FLAGS) -T boot/linker.ld -nostdlib -Wl,--gc-sections \
           -Wl,-Map=$(BUILD_DIR)/$(TARGET).map

SRCS_C := kernel/main.c kernel/clock.c kernel/gpio.c kernel/systick.c kernel/buttons.c kernel/usart.c kernel/spi.c kernel/display.c kernel/font.c kernel/heap.c kernel/task.c kernel/sdcard.c kernel/diskio.c kernel/libc_shim.c
VENDOR_SRCS_C := vendor/fatfs/source/ff.c
SRCS_S := boot/startup_stm32wb55.s

OBJS := $(addprefix $(BUILD_DIR)/,$(SRCS_C:.c=.o)) $(addprefix $(BUILD_DIR)/,$(VENDOR_SRCS_C:.c=.o)) $(addprefix $(BUILD_DIR)/,$(SRCS_S:.s=.o))
DEPS := $(OBJS:.o=.d)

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
	$(CC) $(LDFLAGS) $(OBJS) -o $@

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
backup:
	mkdir -p backups
	dfu-util -a 0 -s 0x08000000:1048576 -U backups/stock_firmware.bin

flash: $(BUILD_DIR)/$(TARGET).bin
	dfu-util -a 0 -s 0x08000000:leave -D $(BUILD_DIR)/$(TARGET).bin

-include $(DEPS)
