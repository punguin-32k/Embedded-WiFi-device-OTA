# R106 安装脚本（生产用）

这个目录放的是**真正发到 R106 设备上的** `start-ota.sh`，不是示例。

打包时复制成 `<src>/start-ota.sh`：

```sh
cp packaging/r106/start-ota.sh build_r106/start-ota.sh
python tools/make_package.py --ver R106-1.0.22-Pxxx --src build_r106 \
  --out Upgrade_Example/r106/R106-1.0.22-Pxxx-r106.zip --route r106 --restart webserver
```

它比 `Upgrade_Example/src/start-ota.sh`（示例）多做了四件事：

1. `data/` 下的路径**逐级对应**目标机绝对路径（`data/m_webui/webui/x` → `/m_webui/webui/x`）
2. P029 遗留：`/usr/bin/fota` 若是裸 ELF 就迁成 `fota.real`，再把包装脚本装回去
3. 补 `/etc/rc5.d/S96fota` 软链（zip 里表达不了软链），并按需拉起守护进程
   —— **绝不能无条件 restart**，安装很可能就是守护进程自己在跑
4. 重启 webserver 让新 ctl 生效：**先用备用端口 18099 试跑 2 秒**，
   起不来就保留旧进程（WebUI 是唯一管理入口，不能赌）

依赖 `OTA_RESTART` 环境变量（由 fota 按 manifest 的 `restart` 数组注入）。
