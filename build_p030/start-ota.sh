#!/bin/sh
set -u
STAGE="${1:-}"; LIST="$STAGE/filelist.txt"
say() { echo "[start-ota] $*"; }
[ -n "$STAGE" ] && [ -f "$LIST" ] || { say "用法: start-ota.sh <解包目录>"; exit 1; }

# ★ 2026-12-13：P029 的包把 /usr/bin/fota 直接覆盖成了 fota 本体（裸 ELF），
#   把 monitor 用来拉起守护进程的包装脚本冲掉了 —— monitor 传的 --resume
#   开源版不认识，rc=2，monitor 就无限重启，还会打断正在跑的升级。
#   先迁移：发现 /usr/bin/fota 是 ELF 就把它挪成 fota.real（那才是真身，
#   也保住了它自带的 CDN 缓存穿透修复），再把包里的包装脚本装回去。
if [ -f /usr/bin/fota ]; then
    head3=$(dd if=/usr/bin/fota bs=1 count=3 2>/dev/null)
    if [ "$head3" = "ELF" ]; then
        say "迁移 fota 布局（ELF -> fota.real）"
        cp -f /usr/bin/fota /usr/bin/fota.real && chmod 755 /usr/bin/fota.real
    fi
fi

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
