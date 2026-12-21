# tel-usb - CH32V203K8T6
#
#   make                 ファームウェアをビルド (build/tel-usb.{elf,hex,bin})
#   make sdk             WCH の SDK を取得して sdk/ に置く (sdk/ が無いときだけ)
#   make flash           WCH-Link (SWD) で書き込み
#   make flash-usb       USB ISP (BOOT0=1 で USB 接続) で書き込み
#   make flash-serial    シリアル ISP (BOOT0=1, USART1 PA9/PA10) で書き込み  [PORT=/dev/ttyUSB0]
#   make USE_HSI=1       外付け水晶の無い基板向け (HSI から 144MHz。USB の動作は保証されない: README)

TARGET   := tel-usb
BUILD    := build
PREFIX   ?= riscv-none-elf-

CC       := $(PREFIX)gcc
OBJCOPY  := $(PREFIX)objcopy
SIZE     := $(PREFIX)size

SDK      := sdk
SDK_URL    := https://github.com/openwch/ch32v20x.git
SDK_COMMIT := baef0054588f4826548429ff4e7a9257d752ef2f

ifeq ($(wildcard $(SDK)/Core/core_riscv.c),)
ifneq ($(filter-out sdk clean,$(or $(MAKECMDGOALS),all)),)
$(error $(SDK)/ に WCH の SDK がありません。先に make sdk を実行してください)
endif
endif

SRCS     := $(wildcard src/*.c) \
            $(SDK)/Core/core_riscv.c \
            $(SDK)/Debug/debug.c \
            $(addprefix $(SDK)/Peripheral/src/ch32v20x_, adc.c dma.c gpio.c misc.c rcc.c tim.c usart.c)
ASMS     := $(SDK)/Startup/startup_ch32v20x_D6.S
LDSCRIPT := $(SDK)/Ld/Link.ld

INCS     := -Isrc -I$(SDK)/Core -I$(SDK)/Debug -I$(SDK)/Peripheral/inc
DEFS     := -DCH32V20x_D6
ifeq ($(USE_HSI),1)
DEFS     += -DUSE_HSI
endif

ARCH     := -march=rv32imac_zicsr_zifencei -mabi=ilp32 -msmall-data-limit=8 -mno-save-restore
CFLAGS   := $(ARCH) -Os -g -std=gnu11 -Wall -Wextra -Wno-unused-parameter \
            -ffunction-sections -fdata-sections -fno-common $(DEFS) $(INCS) -MMD -MP
# WCH の SDK は警告が多いので SDK 部分だけ抑える
SDK_CFLAGS := -w
ASFLAGS  := $(ARCH) -g -x assembler-with-cpp $(DEFS) $(INCS)
LDFLAGS  := $(ARCH) -T $(LDSCRIPT) -nostartfiles -Wl,--gc-sections \
            -Wl,-Map=$(BUILD)/$(TARGET).map --specs=nano.specs --specs=nosys.specs

OBJS     := $(SRCS:%.c=$(BUILD)/%.o) $(ASMS:%.S=$(BUILD)/%.o)

# 書き込みツールはデバイスファイルへのアクセスのため root で実行する
SUDO     := $(if $(filter 0,$(shell id -u)),,sudo)
PORT     ?= /dev/ttyUSB0

.PHONY: all clean sdk flash flash-usb flash-serial size FORCE

all: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).hex $(BUILD)/$(TARGET).bin size

# コンパイルの設定 (USE_HSI など) を記録し、変わったら全部作り直す
FLAGS_FILE := $(BUILD)/flags
$(FLAGS_FILE): FORCE
	@mkdir -p $(dir $@)
	@echo '$(CC) $(CFLAGS)' | cmp -s - $@ || echo '$(CC) $(CFLAGS)' > $@

$(OBJS): $(FLAGS_FILE)

$(BUILD)/$(TARGET).elf: $(OBJS) $(LDSCRIPT)
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

$(BUILD)/%.hex: $(BUILD)/%.elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD)/%.bin: $(BUILD)/%.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/src/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/$(SDK)/%.o: $(SDK)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SDK_CFLAGS) -c -o $@ $<

$(BUILD)/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c -o $@ $<

size: $(BUILD)/$(TARGET).elf
	@$(SIZE) $<

flash: $(BUILD)/$(TARGET).elf
	$(SUDO) wlink flash --chip CH32V20X $<

flash-usb: $(BUILD)/$(TARGET).bin
	$(SUDO) wchisp -u flash $<

flash-serial: $(BUILD)/$(TARGET).bin
	$(SUDO) wchisp -s -p $(PORT) flash $<

# ---- WCH の SDK の取得 (EVT/EXAM/SRC だけ) ----
SDK_TMP  := $(BUILD)/sdk-src

ifeq ($(wildcard $(SDK)/Core/core_riscv.c),)
sdk:
	git init -q $(SDK_TMP)
	git -C $(SDK_TMP) sparse-checkout set --no-cone /EVT/EXAM/SRC/
	git -C $(SDK_TMP) fetch -q --depth 1 $(SDK_URL) $(SDK_COMMIT)
	git -C $(SDK_TMP) checkout -q FETCH_HEAD
	mkdir -p $(SDK)
	cp -R $(SDK_TMP)/EVT/EXAM/SRC/. $(SDK)/
else
sdk:
	@echo "$(SDK)/ は取得済みです"
endif

clean:
	rm -rf $(BUILD)

-include $(OBJS:.o=.d)
