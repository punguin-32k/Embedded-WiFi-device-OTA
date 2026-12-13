**English** | [简体中文](README.zh-CN.md) | [繁體中文](README.zh-TW.md) | [日本語](README.ja.md) | [한국어](README.ko.md) | [Deutsch](README.de.md) | [Français](README.fr.md) | [Español](README.es.md) | [Русский](README.ru.md)

---

# Embedded-WiFi-device-OTA

A small OTA client for embedded Linux / WiFi devices. It **checks, downloads and verifies** —
the actual installation is delegated to a `start-ota.sh` script shipped inside the package.

Not tied to any specific product: swap the device, swap the install strategy, the binary stays the same.

- Single process, no third-party dependencies (only `curl` and `unzip` on the system)
- Built-in SHA-256 (no OpenSSL linkage)
- INI configuration
- MIT licensed

---

## What it does / does not do

```
fota (this program)                    upgrade package (zip)
├─ reads .ini for the server URL      ├─ manifest.json   version / model / file list
├─ downloads latest.json, compares    ├─ start-ota.sh    the script that really installs
├─ downloads the package to tmpfs     └─ data/ system/   the files to install
├─ unzips it
├─ validates manifest.json (schema)
├─ verifies sha256 of every file
├─ writes filelist.txt
└─ runs `sh start-ota.sh <dir>`   ← hand-over point
```

**It never replaces a file itself.** Backup, atomic replacement and service restarts all live in
`start-ota.sh`, because every product has different paths, service names and rollback rules.

The benefit is direct: fixing install logic only needs a new package, not a new `fota` binary.

---

## Quick start

```sh
# 1. build
make                             # native
make CROSS=aarch64-linux-gnu-    # cross-compile (static recommended)

# 2. point it at a server (packages live under Upgrade_Example/personal/)
./fota -set server_url https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal
./fota -v                        # confirm

# 3. use
./fota -c                        # check for updates
./fota -d                        # download and install
./fota -status                   # show state
./fota -rollback                 # regret it
```

---

## Command line

| Command | Purpose |
|---|---|
| `fota` | Daemon mode: polls `<work_dir>/job` every 5 s (for supervisors) |
| `fota -h` | Help |
| `fota -v` | Version info (binary / current firmware / server / config path) |
| `fota -c` | Check (exit: 0 update available / 1 up to date / 2 not configured / 3 network error / 4 bad package) |
| `fota -d` | Download and install (check + download + install) |
| `fota -status` | Print state as `KEY=VALUE` lines, easy for UIs to parse |
| `fota -apply <zip>` | Verify and install a local package |
| `fota -verify <zip>` | Verify only, touches nothing |
| `fota -rollback` | Roll back using the backup |
| `fota -set <k> <v>` | Write a config value |
| `fota -g <k>` | Read a config value |
| `fota -conf <path>` | Use a specific config file (or env `OTA_INI`) |

The daemon reads `<work_dir>/job`, one line:

```
update            check + download + install
check             check only
apply /path/x.zip install a local package
```

Handy for external triggers (cron, buttons, host commands). The file is removed after processing.

---

## Configuration

Defaults to `/etc/ota.ini`; override with `-conf` or `OTA_INI`.

```ini
[ota]
fota_enable       = 1

# ① simple mode: a complete base URL
server_url        = https://raw.githubusercontent.com/user/repo/main/Upgrade_Example/personal
backup_server_url = https://cdn.jsdelivr.net/gh/user/repo@main/Upgrade_Example/personal

# ② split mode: used when server_url is empty
HOST_FIELD        = ota.example.com
UP_SERVER_PORT    = 8080
URI_FIELD         = /ota/firmware
UP_SERVER_NAME    = ota.example.com

zip_password      =
token             =
work_dir          = /tmp/ota
model             =
```

| Key | Meaning |
|---|---|
| `fota_enable` | `1`/`0`, master switch. When `0`, `-c`/`-d` refuse (`-apply` still works for the factory line) |
| `server_url` | Base URL; must contain `latest.json` and the packages |
| `backup_server_url` | Fallback server, used automatically when the primary fails. **The download then uses the server that answered** |
| `HOST_FIELD` / `UP_SERVER_PORT` / `URI_FIELD` | Split mode: host, port (default 80) and path prefix |
| `UP_SERVER_NAME` | Split mode: HTTP `Host:` header (virtual hosts) |
| `zip_password` | Package password (AES-256 container, see below) |
| `asset_prefix` | Optional package-name prefix; empty means no check |
| `token` | Optional token for private servers |
| `work_dir` | Temp dir, **must be writable, tmpfs preferred** |
| `model` | Model id, compared with `manifest.route` when non-empty |

Address priority:

```
server_url / backup_server_url set -> use it directly
else HOST_FIELD set               -> http://HOST_FIELD[:UP_SERVER_PORT]URI_FIELD
else                              -> error (-c returns 2)
```

State files live next to the config: `ota.status`, `ota.ver`.

### Package decryption

Most device `unzip` builds do **not** support `-P` (BusyBox only has `[-lnopq]`), so the password
is not zip encryption: the whole zip is wrapped in **AES-256-CBC** and `fota` decrypts it before `unzip`.

```sh
openssl enc -aes-256-cbc -md sha256 -salt -in pkg.zip -out pkg.zip.enc -pass pass:secret
```

> `-md sha256` must be explicit: openssl 1.0 defaults to md5, 1.1+ to sha256.

---

## Server contract

You only need two things, served statically:

```
<server_url>/latest.json    version + changelog (a few KB) — no need to fetch the package to check
<server_url>/<file>         the package itself
```

### latest.json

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

| Field | Meaning |
|---|---|
| `ver` | Version. Comparison uses the **last `V<number>`** token, so `V92`, `v92.1` or `SZ50-V510-AC886-V92` all work |
| `date` | Release date, shown by UIs |
| `notes` | Changelog, `\n` separated; the upgrade page renders it |
| `file` | Package filename, relative to `server_url` |
| `sha256` / `size` | Whole-package hash and size |

### Staged upgrades (`via`)

```json
{
  "ver": "V95",
  "via": { "ver": "V93", "file": "SZ50-Air-V93-xxxx.zip", "sha256": "…", "size": 123 }
}
```

A device on V88 sees V95 with `via: V93`; since 93 > 88 it installs **V93 first**, then on the next
check it goes to V95. `via` may be nested (`V95 -> V93 -> V90`); fota walks inward and picks the
**last step still newer than the local version**.

---

## Package format

```
manifest.json      schema / version / model / reboot / restart[] / files[]
start-ota.sh       the installer
data/...           installed to /mnt/data/...
system/...         installed to /...            (e.g. system/usr/bin/fota -> /usr/bin/fota)
```

`manifest.json`:

```json
{
  "schema": 1,
  "ver": "SZ50-V510-AC886-V92",
  "route": "ac886",
  "reboot": true,
  "restart": [],
  "files": [{ "path": "data/meig/etc/svc/v510ctl", "sha256": "…", "size": 775720, "mode": "755" }]
}
```

`route` is compared with `model` when both are set, so an AX1200 never installs an AC886 package.

### start-ota.sh contract

`fota` hands over a directory containing `filelist.txt` (`path|sha256|mode` per line) plus the
extracted tree, and passes `OTA_VER`, `OTA_ROUTE`, `OTA_REBOOT`, `OTA_RESTART` in the environment.

The bundled script does: back up to tmpfs → remount `/` rw when `system/` entries exist →
`cp … .new` / `chmod` / `sync` / `mv -f` → re-verify → restart services or reboot.

> Never overwrite a running binary in place: `cp` to `.new`, `chmod`, `sync`, then `mv -f`
> (rename is atomic). This is the single most common way to brick an embedded device.

---

## Using GitHub as the update server

Put the packages under `Upgrade_Example/personal/`, point `server_url` at
`https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal`, and publish a new
version by committing a new zip plus an updated `latest.json`.

Two practical notes:

- **Name packages with a content hash** (`SZ50-Air-V92-<sha8>.zip`). `raw.githubusercontent.com`
  caches by name for minutes; reusing a name means devices download the old bytes.
- In mainland China `raw.githubusercontent.com` is often unreachable; the built-in fallback is the
  jsDelivr mirror `https://cdn.jsdelivr.net/gh/<user>/<repo>@main/...`.

---

## Security notes

- Every file is verified against `manifest.json` **before** installation; a mismatch aborts.
- The package itself is only verified if you check `sha256` from `latest.json` — `fota` currently
  trusts the transfer for the zip container and verifies each payload file after extraction.
- There is **no signature** yet. If your threat model includes a hostile update server, add a
  signature over `latest.json` and verify it with an embedded public key.
- `fota` never runs a package without a `manifest.json`; a plain zip is rejected.

## License

MIT. See [LICENSE](LICENSE).

---

## 仓库内容说明（2026-12-13）

本仓库只放 **fota 源码 + 打包工具 + 发布用的升级包**。

- `src/` `tools/` `Makefile` —— C 源码与打包脚本（本工程的主体）
- `Upgrade_Example/r106/` —— R106 的发布包与 `latest.json`，由 fota 直接消费
- `packaging/r106/start-ota.sh` —— R106 生产用的安装脚本（不是示例）

开发阶段那批 `hotfix/vN/` 临时热修载荷已经删除：现在改 ctl 走正式 OTA 包，
不再往仓库里塞固件网页副本。包内页面（html/js）属于固件资产，不该出现在这里。
