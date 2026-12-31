CROSS_COMPILE ?= arm-none-eabi-
CC      := $(CROSS_COMPILE)gcc
OBJCOPY := $(CROSS_COMPILE)objcopy
OBJDUMP := $(CROSS_COMPILE)objdump
SIZE    := $(CROSS_COMPILE)size

CFLAGS  := -Wall -Wextra -Werror -Os -ffreestanding -nostdlib -nostartfiles \
           -march=armv7-a -marm -fno-pic -fno-stack-protector -Iinclude
LDFLAGS := -T board/mt5867/mt5867.lds -nostdlib -Wl,--build-id=none

SRCS := arch/arm/start.S \
        board/mt5867/mt5867_gic.c \
        board/mt5867/mt5867_except.c \
        board/mt5867/mt5867_timer.c \
        board/mt5867/mt5867_mmu.c \
        drivers/mt5867_uart.c \
        drivers/mt5867_clk.c \
        drivers/mt5867_pm.c \
        drivers/mt5867_miu.c \
        drivers/mt5867_gpio.c \
        drivers/mt5867_i2c.c \
        drivers/mt5867_sar.c \
        drivers/mt5867_emac.c \
        drivers/mt5867_fcie.c \
        drivers/mt5867_osd.c \
        drivers/mt5867_ir_pwm.c \
        lib/libc.c \
        lib/crc32.c \
        lib/lz4.c \
        lib/malloc.c \
        common/env.c \
        common/mmc.c \
        common/gpt.c \
        common/sparse.c \
        common/bcb.c \
        common/ext4.c \
        common/net.c \
        common/xmodem.c \
        common/image.c \
        common/boot.c \
        common/shell.c \
        board/mt5867/mt5867_board.c

OBJS := $(SRCS:.S=.o)
OBJS := $(OBJS:.c=.o)

TARGET := build/mt5867_bsp

.PHONY: all clean dump

all: $(TARGET).bin

build:
	mkdir -p build

%.o: %.S
	$(CC) $(CFLAGS) -c $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJS) board/mt5867/mt5867.lds | build
	$(CC) $(CFLAGS) $(OBJS) $(LDFLAGS) -o $@
	$(SIZE) $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

dump: $(TARGET).elf
	$(OBJDUMP) -d -h $<

clean:
	rm -rf build $(OBJS)
