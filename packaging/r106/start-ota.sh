#!/bin/sh
set -u
STAGE="${1:-}"; LIST="$STAGE/filelist.txt"
say() { echo "[start-ota] $*"; }
[ -n "$STAGE" ] && [ -f "$LIST" ] || { say "用法: start-ota.sh <解包目录>"; exit 1; }

# ★ 2026-12-13：P029 的包把 /usr/bin/fota 覆盖成了 fota 本体（裸 ELF），
#   把 monitor 用来拉起守护进程的包装脚本冲掉了 —— monitor 传的 --resume
#   开源版不认识，rc=2，monitor 就无限重启，还会打断正在跑的升级。
#   先迁移：发现 /usr/bin/fota 是 ELF 就把它挪成 fota.real（那才是真身），
#   再把包里的包装脚本装回去。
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

# ★ P034：root 只读自愈脚本的 rc 入口（同样是软链，zip 里带不了）
if [ -f /etc/init.d/rootrw ]; then
    chmod 755 /etc/init.d/rootrw
    [ -d /etc/rc5.d ] && ln -sf ../init.d/rootrw /etc/rc5.d/S03rootrw
fi

# ★ P031：fota 开机自启。zip 里没法带软链，rc5.d 的入口在这里补。
if [ -f /etc/init.d/fota ]; then
    chmod 755 /etc/init.d/fota
    if [ -d /etc/rc5.d ]; then
        ln -sf ../init.d/fota /etc/rc5.d/S96fota
        say "开机自启已启用（/etc/rc5.d/S96fota）"
    fi
    # 只有守护进程没在跑时才拉起它。
    # ★ 绝对不能无条件 restart：这次安装很可能就是它（daemon）在跑，
    #   restart 会先 kill 掉它 —— 等于把自己爹宰了，安装最后以 fail 收场、
    #   状态永远停在 installing，守护进程也不会再起来。
    if /etc/init.d/fota running; then
        # ★ P041：只有包内真的更新了 fota.real 才需要延迟重启守护进程。
        #   原 8 秒定时太短：install 超过 8 秒（P041 多了 ledctl 重启）时会把
        #   正在等 start-ota 返回、负责写 ok / ota.ver 的守护进程杀掉，状态卡在 installing。
        if [ -f "$STAGE/data/usr/bin/fota.real" ]; then
            say "fota 守护进程已在运行，包内更新了 fota.real，25 秒后延迟重启"
            ( sleep 25; /etc/init.d/fota restart ) >/dev/null 2>&1 &
        else
            say "fota 守护进程已在运行，包内未更新 fota.real，不重启"
        fi
    else
        ( sleep 3; /etc/init.d/fota start ) >/dev/null 2>&1 &
        say "fota 守护进程将在 3 秒后拉起"
    fi
fi

# ★★ P031：重启 webserver，让新的 ctl 真正跑起来。
#   manifest 里的 restart:[webserver] 只是把名字塞进环境变量 OTA_RESTART，
#   **真正去重启的活儿是安装脚本的事** —— 我们之前没做，结果 P029/P030 换了好几版
#   /usr/bin/webserver，跑的还是老进程（/proc/<pid>/exe 指向 (deleted)），
#   版本号变了、行为没变。注意这个进程是孤儿（ppid=1），没人会替我们拉起。
#
#   先拿备用端口 18099 试跑 2 秒：能活着才动线上那个，否则保持原样（宁可功能不生效，
#   也不能把 WebUI 弄没了 —— 那是唯一的管理入口）。
case "${OTA_RESTART:-}" in
*webserver*)
    if [ -x /usr/bin/webserver ]; then
        smoke=0
        oldlist=" $(pidof webserver 2>/dev/null) "
        setsid /usr/bin/webserver 18099 </dev/null >/dev/null 2>&1 &
        sleep 2
        for p in $(pidof webserver 2>/dev/null); do
            case "$oldlist" in
            *" $p "*) ;;                                  # 老进程，留着
            *)        smoke=1; kill "$p" 2>/dev/null ;;   # 试跑出来的新进程
            esac
        done
        if [ "$smoke" = "1" ]; then
            old=$(pidof webserver 2>/dev/null)
            [ -n "$old" ] && kill $old 2>/dev/null
            sleep 1
            setsid /usr/bin/webserver </dev/null >/dev/null 2>&1 &
            sleep 2
            new=$(pidof webserver 2>/dev/null)
            if [ -n "$new" ]; then
                say "webserver 已重启（pid $new）"
            else
                say "!! webserver 没起来，沿用旧进程（重启设备后生效）"
            fi
        else
            say "!! 新 webserver 试跑失败，保留旧进程（重启设备后再看）"
        fi
    fi
    ;;
esac

# ★ P041：重启 ledctl，让新的黄灯逻辑/相位修复立即生效（不要求整机重启）
case "${OTA_RESTART:-}" in
*ledctl*)
    if [ -x /etc/init.d/ledctl ]; then
        /etc/init.d/ledctl restart >/dev/null 2>&1 || true
        say "ledctl 已重启"
    fi
    ;;
esac

# ★ 包里有 implver-init 就立刻跑一遍，让 mgdb 的"实现版本"马上跟上。
if [ -x /etc/init.d/implver-init ]; then
    say "刷新实现版本"
    /etc/init.d/implver-init >/dev/null 2>&1 || true
fi

say "完成：${OTA_VER:-unknown}"; exit 0
