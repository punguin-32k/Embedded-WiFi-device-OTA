#!/bin/sh
# start-ota.sh -- 示例安装脚本（随包分发，由 fota 调用）
#
# 契约：
#   fota 负责：下载、校验 manifest.json、校验每个文件 sha256、生成 filelist.txt
#   本脚本负责：怎么把这些文件装到目标位置（本脚本 = 你的产品策略）
#
# 调用方式：
#   sh start-ota.sh <解包目录>
#   $1 目录里已经有：filelist.txt（每行 路径|sha256|权限）、包内容本体
#   环境变量：OTA_VER / OTA_ROUTE / OTA_REBOOT / OTA_RESTART
#
# 本示例：
#   把包里 data/ 下的文件装到 /tmp/ota-demo/<相对路径>，
#   用"cp 到 .new → chmod → mv 覆盖"的方式避免覆盖正在运行的文件。
#   真机上把 ROOT 换成你的挂载点（例如 /mnt/data 或 /）即可。

set -u

STAGE="${1:-}"
ROOT="${OTA_ROOT:-/tmp/ota-demo}"
LIST="$STAGE/filelist.txt"

say() { echo "[start-ota] $*"; }

[ -n "$STAGE" ] && [ -f "$LIST" ] || { say "用法: start-ota.sh <解包目录>"; exit 1; }

say "版本=${OTA_VER:-?} 机型=${OTA_ROUTE:-?} 目标=$ROOT"

fail=0
while IFS='|' read -r rel sha mode; do
    src="$STAGE/$rel"
    dst="$ROOT/$rel"
    dir=$(dirname "$dst")

    [ -f "$src" ] || { say "包内缺文件：$rel"; fail=1; break; }
    mkdir -p "$dir" || { say "建目录失败：$dir"; fail=1; break; }

    cp -f "$src" "$dst.new" || { say "拷贝失败：$rel"; fail=1; break; }
    chmod "${mode:-644}" "$dst.new" || { say "chmod 失败：$rel"; fail=1; break; }
    sync
    mv -f "$dst.new" "$dst" || { say "替换失败：$rel"; fail=1; break; }
    sync
    say "装好 $rel -> $dst"
done < "$LIST"

[ "$fail" = "0" ] || { say "安装失败"; exit 1; }

say "完成：${OTA_VER:-unknown}"
say "（演示脚本，文件落在 $ROOT；真机请按你的产品改写）"
exit 0
