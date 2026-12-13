#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""make_package.py -- 打一个 fota 能装的升级包

包结构（zip 内）：
    manifest.json     版本/机型/文件清单
    start-ota.sh      安装脚本（由你的项目提供，fota 只负责调用）
    <任意前缀>/...    要装的文件树，前缀含义由 start-ota.sh 自己解释

用法：
    python3 tools/make_package.py \\
        --ver v2 \\
        --src Upgrade_Example/src \\
        --start-ota Upgrade_Example/src/start-ota.sh \\
        --out Upgrade_Example/demo-ota-v2.zip \\
        --restart "myapp,myagent" \\
        --reboot

--src 里除 start-ota.sh 之外的所有文件都会进包，路径就是它在 --src 下的相对路径。
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import zipfile

SKIP_DIRS = {"__pycache__", ".git"}
SKIP_NAMES = {".DS_Store", "Thumbs.db", "start-ota.sh"}


def die(msg: str) -> None:
    print("[ERR] " + msg)
    sys.exit(1)


def walk(root: str) -> list[tuple[str, str]]:
    out = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for fn in filenames:
            if fn in SKIP_NAMES:
                continue
            ap = os.path.join(dirpath, fn)
            rel = os.path.relpath(ap, root).replace("\\", "/")
            out.append((rel, ap))
    return sorted(out)


def sha256_of(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def mode_for(path: str, rel: str) -> str:
    """决定包内文件的权限位。

    优先看源文件的实际执行位；在 Windows 上打包时没有执行位（st_mode 恒为
    0o666），所以再按**目标路径惯例**兜一层 —— 嵌入式固件里 /usr/bin、/etc/init.d
    下的东西必须可执行，漏掉会让设备上出现"文件在、跑不起来"的鬼问题。
    """
    if os.stat(path).st_mode & 0o111:
        return "755"
    if rel.endswith(".sh"):
        return "755"
    tail = "/" + rel.replace("\\", "/").lstrip("/")
    for hint in ("/usr/bin/", "/usr/sbin/", "/etc/init.d/", "/bin/", "/sbin/",
                 "/etc/rc.d/", "/usr/libexec/"):
        if hint in tail:
            return "755"
    return "644"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--ver", required=True, help="版本号，写进 manifest 与 latest.json")
    ap.add_argument("--src", required=True, help="要装的文件树根目录")
    ap.add_argument("--out", required=True, help="输出 zip 路径")
    ap.add_argument("--start-ota", default="", help="安装脚本，默认 <src>/start-ota.sh")
    ap.add_argument("--route", default="any", help="机型标识，fota 会与配置里的 model 比对")
    ap.add_argument("--restart", default="", help="需要重启的服务名，逗号分隔")
    ap.add_argument("--reboot", action="store_true", help="装完重启整机")
    ap.add_argument("--password", default="",
                    help="加密升级包（AES-256-CBC），产物名加 .enc 后缀")
    a = ap.parse_args()

    if not os.path.isdir(a.src):
        die("找不到 --src 目录: " + a.src)
    start = a.start_ota or os.path.join(a.src, "start-ota.sh")
    if not os.path.isfile(start):
        die("找不到安装脚本: " + start)

    files = walk(a.src)
    if not files:
        die("--src 里没有文件")

    entries = []
    for rel, path in files:
        entries.append({
            "path": rel,
            "sha256": sha256_of(path),
            "size": os.path.getsize(path),
            "mode": mode_for(path, rel),
        })

    manifest = {
        "schema": 1,
        "ver": a.ver,
        "route": a.route,
        "reboot": bool(a.reboot),
        "restart": [x.strip() for x in a.restart.split(",") if x.strip()],
        "files": entries,
    }

    os.makedirs(os.path.dirname(os.path.abspath(a.out)) or ".", exist_ok=True)
    with zipfile.ZipFile(a.out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.writestr("manifest.json", json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
        z.write(start, "start-ota.sh")
        for rel, path in files:
            z.write(path, rel)

    final = a.out
    if a.password:
        if not shutil.which("openssl"):
            die("要用 --password 需要本机有 openssl")
        enc = a.out + ".enc"
        # -md sha256 必须写死：openssl 1.0 默认 md5、1.1+ 默认 sha256
        subprocess.run(["openssl", "enc", "-aes-256-cbc", "-md", "sha256", "-salt",
                        "-in", a.out, "-out", enc, "-pass", "pass:" + a.password],
                       check=True)
        os.remove(a.out)
        final = enc
        print("已加密: %s" % enc)

    total = sum(e["size"] for e in entries)
    digest = sha256_of(final)
    print("包: %s" % final)
    print("    %s / %d 个文件 / %.1f KB（压缩后 %.1f KB）"
          % (a.ver, len(entries), total / 1024.0, os.path.getsize(final) / 1024.0))
    print("    sha256 = %s" % digest)
    print()
    print("把下面这段写进服务器目录的 latest.json：")
    print(json.dumps({
        "ver": a.ver,
        "file": os.path.basename(final),
        "sha256": digest,
        "size": os.path.getsize(final),
    }, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
