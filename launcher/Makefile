# Cardputer Zero Launcher — build (run from launcher/)
#   make host      native simulator binary (uses test-assets)
#   make device    cross-compile aarch64 binary (needs aarch64-linux-gnu-gcc)
#   make shots     render screenshots into build/shots

CC      ?= cc
CROSS   ?= aarch64-linux-gnu-
SRC     := src/gfx.c src/system.c src/app.c src/main.c src/lunar.c src/audio.c src/term.c
HDRS    := src/app.h src/gfx.h src/system.h src/lunar.h src/audio.h src/term.h
SWITCH_SRC  := src/gfx.c src/system.c src/switcher.c
SWITCH_HDRS := src/gfx.h src/system.h
ROOT_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
APP_VERSION ?= $(shell cat "$(ROOT_DIR)/VERSION" 2>/dev/null || echo 0.1.0)

CFLAGS  ?= -O2 -std=gnu11 -Wall -Wextra -Wno-unused-parameter
CFLAGS  += -ffunction-sections -fdata-sections -Isrc -Ithird_party -DZERO_VERSION='"$(APP_VERSION)"'
LDLIBS  += -Wl,--gc-sections -lm -ldl -lpthread

HOST_BIN := build/launcher-host
DEV_BIN  := build/zero-launcher
SWITCH_HOST_BIN := build/zero-launcher-switcher-host
SWITCH_DEV_BIN  := build/zero-launcher-switcher
SHOTS    := home lock cats cats_sys screen darktime sound wifi wifilist wifipass bt btlist btscan ext battery datetime timeinfo timeset system storage about device lang font confirm text ethinfo speaker drawer drawer2 bar bar_wifi bar_power bar_clock quick_bright quick_vol quick_wifi quick_bt quick_batt quick_power quick_clock menu dev user userinfo adb confirmtime launcher launcher_off bar_settings bar_edit bar_custom bar_nozero cli python move lp ssh ipinfo snake tank nerd help osd wifi_off wifisaved userrename userpass userconfirm lockkey lockpass lockpassedit lockdots

.PHONY: all host device clean shots switch-shots font-check version

version:
	@echo "$(APP_VERSION)"

all: host

font-check:
	@python3 tools/font_scale_scan.py --verify src/system.c test-assets/share/font

host: font-check $(HOST_BIN) $(SWITCH_HOST_BIN)

$(HOST_BIN): $(SRC) $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDLIBS)

$(SWITCH_HOST_BIN): $(SWITCH_SRC) $(SWITCH_HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(SWITCH_SRC) $(LDLIBS)

device: font-check $(DEV_BIN) $(SWITCH_DEV_BIN)

$(DEV_BIN): $(SRC) $(HDRS)
	@mkdir -p build
	$(CROSS)gcc $(CFLAGS) -static -o $@ $(SRC) $(LDLIBS)

$(SWITCH_DEV_BIN): $(SWITCH_SRC) $(SWITCH_HDRS)
	@mkdir -p build
	$(CROSS)gcc $(CFLAGS) -static -o $@ $(SWITCH_SRC) $(LDLIBS)

clean:
	rm -rf build/launcher-host build/zero-launcher build/zero-launcher-switcher-host build/zero-launcher-switcher

shots: $(HOST_BIN)
	@mkdir -p build/shots
	@for s in $(SHOTS); do \
		./$(HOST_BIN) --screen $$s build/shots/$${s}_zh.ppm zh >/dev/null 2>&1 || echo "fail zh $$s"; \
		./$(HOST_BIN) --screen $$s build/shots/$${s}_en.ppm en >/dev/null 2>&1 || echo "fail en $$s"; \
	done
	@ls build/shots | wc -l

SWITCH_SHOTS := main edit confirm deployed switch-confirm switching

switch-shots: $(SWITCH_HOST_BIN)
	@mkdir -p build/switch-shots
	@for s in $(SWITCH_SHOTS); do \
		./$(SWITCH_HOST_BIN) --screen $$s build/switch-shots/$${s}_zh.ppm zh >/dev/null 2>&1 || echo "fail zh $$s"; \
		./$(SWITCH_HOST_BIN) --screen $$s build/switch-shots/$${s}_en.ppm en >/dev/null 2>&1 || echo "fail en $$s"; \
	done
	@ls build/switch-shots | wc -l
