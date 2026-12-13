#!/bin/sh
set -u
STAGE="${1:-}"; LIST="$STAGE/filelist.txt"
say() { echo "[start-ota] $*"; }
[ -n "$STAGE" ] && [ -f "$LIST" ] || { say "用法: start-ota.sh <解包目录>"; exit 1; }
fail=0
while IFS='|' read -r rel sha mode; do
    case "$rel" in data/*) ;; *) continue ;; esac
    src="$STAGE/$rel"; dst="/${rel#data/}"; dir=$(dirname "$dst")
    [ -f "$src" ] || { say "缺文件：$rel"; fail=1; break; }
    mkdir -p "$dir" || { fail=1; break; }
    cp -f "$src" "$dst.new" && chmod "${mode:-644}" "$dst.new" && sync && mv -f "$dst.new" "$dst" || { fail=1; break; }
    sync; say "装好 $dst"
done < "$LIST"
[ "$fail" = 0 ] || { say "失败中止"; exit 1; }

# ★ 2026-12-13：包里有 implver-init 就立刻跑一遍，让 mgdb 的"实现版本"马上跟上，
#   不用等下次重启（不然装完版本号还是旧的）。
if [ -x /etc/init.d/implver-init ]; then
    say "刷新实现版本"
    /etc/init.d/implver-init >/dev/null 2>&1 || true
fi

say "完成：${OTA_VER:-unknown}"; exit 0
