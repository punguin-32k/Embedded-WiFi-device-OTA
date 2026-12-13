# Embedded-WiFi-device-OTA -- fota
#
#   make                                    本机编
#   make CROSS=aarch64-linux-gnu-           交叉编（建议 -static）
#   make CONF=/etc/ota.ini                  改默认配置文件路径
#
# 只依赖 libc + 系统 curl/unzip。SHA-256 用自带的 src/sha256.c。

CROSS   ?=
# ★ 不能写 CC ?= cc：make 内置 CC=cc 已经算"定义过"，?= 不生效；
#   而 $(CROSS)$(CC) 拼出来是 aarch64-linux-gnu-cc（不存在）。
#   直接用 := 绑定，命令行 `make CC=clang` 仍可覆盖。
CC      := gcc
CFLAGS  ?= -O2 -Wall -Wextra -std=gnu99
LDFLAGS ?= -static -s
CONF    ?= /etc/ota.ini

BIN  = fota
OBJS = src/main.o src/cli.o src/ota.o src/ini.o src/json.o src/net.o src/util.o src/sha256.o

all: $(BIN)

$(BIN): $(OBJS)
	$(CROSS)$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

$(OBJS): src/*.h

src/%.o: src/%.c
	$(CROSS)$(CC) $(CFLAGS) -Isrc -DOTA_CONF_PATH='"$(CONF)"' -c -o $@ $<

clean:
	rm -f $(BIN) src/*.o

.PHONY: all clean
