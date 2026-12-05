[English](README.md) | **简体中文** | [繁體中文](README.zh-TW.md) | [日本語](README.ja.md) | [한국어](README.ko.md) | [Deutsch](README.de.md) | [Français](README.fr.md) | [Español](README.es.md) | [Русский](README.ru.md)

---

# Embedded-WiFi-device-OTA

给嵌入式 Linux / WiFi 设备用的小型 OTA 客户端：**只负责检查、下载、校验，
安装动作交给升级包里自带的 `start-ota.sh`**。

不绑定任何具体产品 —— 换一套设备、换一种安装方式，只要换包里的脚本，本体不用重编。

- 单进程、无第三方依赖（只需要系统里有 `curl`、`unzip`）
- SHA-256 自带实现，不链 OpenSSL
- 配置用 `.ini`
- MIT 协议

---

## 它做什么 / 不做什么

```
fota（本程序）                         升级包（zip）
├─ 读 .ini 拿服务器地址               ├─ manifest.json   版本/机型/文件清单
├─ 下载 latest.json 比对版本          ├─ start-ota.sh    真正干安装的脚本
├─ 下载固件包到 tmpfs                 └─ ...             要装的文件树
├─ 解压
├─ 校验 manifest.json（结构 + schema）
├─ 逐个校验文件 sha256
├─ 生成 filelist.txt
└─ 调用 sh start-ota.sh <解包目录>  ← 交接点
```

**它绝不替换任何文件。** 备份、原子替换、重启服务这些"危险动作"全部写在
`start-ota.sh` 里 —— 因为每个产品的目标路径、服务名、回滚策略都不一样。

好处很直接：修安装逻辑只要发个新包，不用给用户重刷 `fota` 二进制。

---

## 快速开始

```sh
# 1. 编
make                       # 本机
make CROSS=aarch64-linux-gnu-    # 交叉编（建议静态）

# 2. 配服务器（固件包放在仓库的 Upgrade_Example/personal/ 下）
./fota -set server_url https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal
./fota -v                  # 确认配置

# 3. 用
./fota -c                  # 检查更新
./fota -d                  # 下载并安装
./fota -status             # 看状态
./fota -rollback           # 后悔了
```

---

## 命令行

| 命令 | 作用 |
|---|---|
| `fota` | 守护模式：每 5 秒看一次 `<work_dir>/job`，被 supervisor 拉起时用 |
| `fota -h` | 帮助 |
| `fota -v` | 版本信息（程序 / 当前固件 / 服务器 / 配置路径） |
| `fota -c` | 检查更新（退出码：0 有新版 / 1 已最新 / 2 未配置 / 3 网络错 / 4 没找到包） |
| `fota -d` | 下载并安装（= 检查 + 下载 + 安装） |
| `fota -status` | 打印状态，`KEY=VALUE` 格式，方便前端解析 |
| `fota -apply <zip>` | 校验并安装本地包 |
| `fota -verify <zip>` | 只校验，一个字节都不改 |
| `fota -rollback` | 用备份回滚 |
| `fota -set <k> <v>` | 写配置 |
| `fota -g <k>` | 读配置 |
| `fota -conf <path>` | 指定配置文件（也可用环境变量 `OTA_INI`） |

守护模式的作业文件 `<work_dir>/job` 内容一行：

```
update            检查 + 下载 + 安装
check             只检查
apply /path/x.zip 安装本地包
```

给外部触发器用（定时任务、按键、上位机指令都行），处理完自动删除。

---

## 配置

默认 `/etc/ota.ini`，可用 `make CONF=...` 改编译期默认值，或 `-conf` / `OTA_INI` 覆盖。

```ini
[ota]
fota_enable       = 1

# ① 简单模式：直接给完整根地址
server_url        = https://raw.githubusercontent.com/user/repo/main/Upgrade_Example/personal
backup_server_url =

# ② 分离式：server_url 为空时用下面四个字段拼出地址（厂商 OTA 常在独立机器/端口上）
HOST_FIELD        = ota.example.com
UP_SERVER_PORT    = 8080
URI_FIELD         = /ota/firmware
UP_SERVER_NAME    = ota.example.com

zip_password      =
token             =
work_dir          = /tmp/ota
model             =
```

| 键 | 说明 |
|---|---|
| `fota_enable` | `1`/`0`，自动升级总开关。`0` 时 `-c`/`-d` 直接拒绝（`-apply` 仍可用，给产线/售后用） |
| `server_url` | 升级服务器根地址，下面要有 `latest.json` 和固件包 |
| `backup_server_url` | 备用服务器。主服务器取不到时自动改用它，**下载也走命中那台** |
| `HOST_FIELD` | 分离式：主机（IP 或域名） |
| `UP_SERVER_PORT` | 分离式：端口，默认 80 |
| `URI_FIELD` | 分离式：路径前缀 |
| `UP_SERVER_NAME` | 分离式：非空时作为 HTTP `Host:` 头（虚拟主机、按域名分流） |
| `zip_password` | 升级包解压密码（AES-256 容器，见下） |
| `asset_prefix` | 包名前缀，可选。留空（默认）不校验 |
| `token` | 私有源令牌（可选） |
| `work_dir` | 临时目录，**必须可写且最好 tmpfs** |
| `model` | 机型标识，非空时与包内 `manifest.route` 比对 |

### 地址优先级

```
server_url / backup_server_url 有值  ->  直接用它
否则 HOST_FIELD 有值               ->  http://HOST_FIELD[:UP_SERVER_PORT]URI_FIELD
否则                              ->  报错（-c 返回 2）
```

状态文件写在配置文件同目录：`ota.status`、`ota.ver`。

### 升级包解密

设备的 `unzip` 大多**不支持 `-P`**（BusyBox 就只有 `[-lnopq]`），所以密码不靠 zip 内建加密，
而是把整个 zip 用 **AES-256-CBC** 包一层，`fota` 解开后再交给 `unzip`。

```sh
# 打包并加密（make_package.py --password 会自动做这一步）
openssl enc -aes-256-cbc -md sha256 -salt -in pkg.zip -out pkg.zip.enc -pass pass:你的密码
```

> `-md sha256` 必须显式给：openssl 1.0 默认 md5、1.1+ 默认 sha256，不写清楚两边解不开。
> 没有 `zip_password` 又拿到非 zip 文件时，`fota` 会明确报「包不是 zip，且没有配置 zip_password」。

## 服务器约定

只需要两个东西，静态托管即可：

```
<server_url>/latest.json
<server_url>/<file>
```

`latest.json`（**版本号和更新说明独立于压缩包**，设备只看这几 KB 就能判断）：

```json
{
  "ver": "V92",
  "date": "2026-12-06",
  "notes": "V92\n1. ...\n2. ...",
  "file": "SZ50-Air-V92-baf159ba.zip",
  "sha256": "…",
  "size": 14032830
}
```

| 字段 | 说明 |
|---|---|
| `ver` | 版本号。比对取字符串里**最后一个 `V<数字>`**，所以 `V92`、`v92.1`、`SZ50-V510-AC886-V92` 都能用 |
| `date` | 发布日期，网页展示用 |
| `notes` | 更新内容，`\n` 分行，升级页直接渲染 |
| `file` | 包名，相对于 `server_url` |
| `sha256` / `size` | 整包哈希与字节数 |

> 出货机的老 fota 取**第一个**数字比对（`SZ50-Air-V92` 会取到 50），
> 所以 `ver` 建议写纯 `V92`，老逻辑 92>50、新逻辑 92>85，两边都能触发。

### 分级升级（via）

```json
{
  "ver": "V95",
  "via": { "ver": "V93", "file": "SZ50-Air-V93-xxxx.zip", "sha256": "…", "size": 123 }
}
```

设备在 V88 看到 V95 + `via: V93`，因为 93 > 88，本轮先装 **V93**，下一轮再升 V95。
`via` 可嵌套（`V95 -> V93 -> V90`），fota 由外往内走，取**最后一个仍高于本地版本**的步骤。
不需要分级时删掉这个字段即可。

---

## 白嫖 GitHub 当升级服务器

**这个小工具的定位就是"用仓库当免费 CDN"**，所以示例目录直接放在源码树里：
[`Upgrade_Example/`](Upgrade_Example/)。

做法：

1. 把 `latest.json` 和固件包直接提交进仓库的 `Upgrade_Example/` 目录
2. `server_url` 填这个目录的 raw 地址：

   ```
   https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example
   ```

3. 以后发版 = 换掉目录里的 zip + 改 `latest.json` 的 `ver`，`git push` 完事

优点：不花钱、不用建 CDN、commit 历史本身就是版本记录。
缺点也说清楚：

- raw.githubusercontent.com 在国内**可能被墙**，设备上要能直连（或用你自己的反代）
- 单文件上限约 100 MB，固件特别大就分卷或换 Releases
- 仓库公开 = 谁都能下你的固件；想限制就换私有仓库 + `token`

`Upgrade_Example/` 里已经放了一个能直接跑通的示例包 `demo-ota-v1.zip`。

---

## 升级包格式

```
manifest.json     版本 / 机型 / 文件清单（schema / ver / route / reboot / restart[] / files[]）
start-ota.sh      安装脚本（必须由你的项目提供）
data/...          安装到 /mnt/data/...
system/...        安装到 /...      （例：system/usr/bin/fota -> /usr/bin/fota）
```

> **注意 `system/`**：`/usr/bin` 下的守护脚本（guard、dual_boot、startup_shell）必须能随包更新，
> 否则会出现"ctl 是新版、guard 是老版"的错配。自带的 `start-ota.sh` 会在装 `system/` 前
> `mount -o remount,rw /`，装完（不重启时）再挂回只读。
>
> 打包时**执行位不能信 `os.stat`**（Windows 上没有）—— 按路径判定：
> `usr/bin/`、`.sh`、`.elf`、已知二进制名 → 755，其余 644。

```json
{
  "schema": 1,
  "ver": "v2",
  "route": "any",
  "reboot": false,
  "restart": ["myapp"],
  "files": [
    {"path": "data/app/myapp", "sha256": "…64位…", "size": 12345, "mode": "755"}
  ]
}
```

- `route`：`any` 或你的机型标识，与 `.ini` 的 `model` 比对
- `path`：必须是相对路径，且不能含 `..`（只做安全校验，不规定前缀）
- `mode`：八进制权限字符串，`start-ota.sh` 用它 chmod

打包用 [`tools/make_package.py`](tools/make_package.py)：

```sh
python3 tools/make_package.py \
    --ver v2 \
    --src Upgrade_Example/src \
    --out Upgrade_Example/demo-ota-v2.zip \
    --restart myapp \
    --reboot
```

它会把 `--src` 下的文件树打进包，并顺手打印要写进 `latest.json` 的那段 JSON。

---

## start-ota.sh 契约

由**你的产品**提供，随包分发。

| 输入 | 说明 |
|---|---|
| `$1` | 解包目录，里面有 `filelist.txt` 和包内容 |
| `filelist.txt` | 每行 `路径|sha256|权限`，路径与 `manifest` 里的 `path` 一致 |
| `OTA_VER` / `OTA_ROUTE` / `OTA_REBOOT` / `OTA_RESTART` | 环境变量 |

- **退出码 0 = 成功**，非 0 会让 `fota` 记一条失败状态
- 备份建议放 tmpfs（`/tmp`、`/var/volatile`），别占目标分区的空间
- 替换正在运行的二进制/脚本时**不要就地覆盖**，用 `cp → .new → chmod → sync → mv`
  （直接覆盖会踩 `ETXTBSY` 或者让进程读到半个文件）

参考实现：[`Upgrade_Example/src/start-ota.sh`](Upgrade_Example/src/start-ota.sh)

---

## 依赖

| 依赖 | 用途 | 说明 |
|---|---|---|
| `curl` | HTTPS 下载 | 不把 TLS 链进来，保持零第三方库 |
| `unzip` | 解包 | BusyBox 自带即可 |
| `tar` | 一般由 `start-ota.sh` 做备份 | 同上 |

固件大、或者 flash 紧张时注意：**解压目录必须在 tmpfs**，不要解到只读/小容量分区。

---

## 安全说明

- 校验只有 SHA-256，**没有签名**。`manifest.json` 和文件在同一个包里，
  能改包的人就能让任意内容通过校验。
- 真正的信任锚点是"服务器地址 + 传输层"。想更强就自己加一层签名：
  包旁边放 `start-ota.sh.sig`，让 `fota` 或脚本先验签。
- 公开仓库 = 全世界都能下载你的固件；不想公开就用私有仓库 + `token`。

## License

MIT，见 [LICENSE](LICENSE)。
