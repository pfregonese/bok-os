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

CPU_FLAGS := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard

CFLAGS := $(CPU_FLAGS) -std=c11 -Wall -Wextra -Werror \
          -ffreestanding -fno-common -ffunction-sections -fdata-sections \
          -Iinclude $(addprefix -I,$(CMSIS_INC)) -MMD -MP

ASFLAGS := $(CPU_FLAGS)

LDFLAGS := $(CPU_FLAGS) -T boot/linker.ld -nostdlib -Wl,--gc-sections \
           -Wl,-Map=$(BUILD_DIR)/$(TARGET).map

SRCS_C := kernel/main.c kernel/clock.c kernel/gpio.c kernel/systick.c kernel/buttons.c kernel/usart.c
SRCS_S := boot/startup_stm32wb55.s

OBJS := $(addprefix $(BUILD_DIR)/,$(SRCS_C:.c=.o)) $(addprefix $(BUILD_DIR)/,$(SRCS_S:.s=.o))
DEPS := $(OBJS:.o=.d)

.PHONY: all clean size

all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).bin $(BUILD_DIR)/$(TARGET).hex size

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

-include $(DEPS)
