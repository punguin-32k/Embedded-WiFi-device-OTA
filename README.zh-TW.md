[English](README.md) | [简体中文](README.zh-CN.md) | **繁體中文** | [日本語](README.ja.md) | [한국어](README.ko.md) | [Deutsch](README.de.md) | [Français](README.fr.md) | [Español](README.es.md) | [Русский](README.ru.md)

---

# Embedded-WiFi-device-OTA

給嵌入式 Linux / WiFi 裝置用的小型 OTA 用戶端：**只負責檢查、下載、校驗**，
真正的安裝動作交給升級包內附的 `start-ota.sh`。

不綁定任何特定產品 —— 換一套裝置、換一種安裝方式，只要換包裡的腳本，本體不用重編。

- 單一程序、無第三方依賴（系統只要有 `curl`、`unzip`）
- 內建 SHA-256 實作，不連結 OpenSSL
- 以 `.ini` 設定
- MIT 授權

---

## 它做什麼 / 不做什麼

```
fota（本程式）                        升級包（zip）
├─ 讀 .ini 取得伺服器位址             ├─ manifest.json   版本／機型／檔案清單
├─ 下載 latest.json 比對版本          ├─ start-ota.sh    真正執行安裝的腳本
├─ 下載封裝到 tmpfs                   └─ data/ system/   要安裝的檔案
├─ 解壓縮
├─ 校驗 manifest.json（結構）
├─ 逐一校驗檔案 sha256
├─ 產生 filelist.txt
└─ 呼叫 sh start-ota.sh <解壓目錄>   ← 交接點
```

**它絕不替換任何檔案。** 備份、原子替換、重啟服務這些「危險動作」全部寫在
`start-ota.sh` 裡 —— 因為每個產品的路徑、服務名稱、回滾策略都不同。

好處很直接：修正安裝邏輯只要發一個新包，不必給使用者重刷 `fota` 二進位檔。

---

## 快速開始

```sh
# 1. 編譯
make                             # 本機
make CROSS=aarch64-linux-gnu-    # 交叉編譯（建議靜態）

# 2. 設定伺服器（固件包放在 Upgrade_Example/personal/ 下）
./fota -set server_url https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal
./fota -v                        # 確認設定

# 3. 使用
./fota -c                        # 檢查更新
./fota -d                        # 下載並安裝
./fota -status                   # 查看狀態
./fota -rollback                 # 後悔了
```

---

## 命令列

| 命令 | 作用 |
|---|---|
| `fota` | 守護模式：每 5 秒看一次 `<work_dir>/job`，由 supervisor 拉起時使用 |
| `fota -h` | 說明 |
| `fota -v` | 版本資訊（程式／目前固件／伺服器／設定檔路徑） |
| `fota -c` | 檢查更新（結束碼：0 有新版本／1 已最新／2 未設定／3 網路錯誤／4 找不到包） |
| `fota -d` | 下載並安裝（= 檢查 + 下載 + 安裝） |
| `fota -status` | 以 `KEY=VALUE` 輸出狀態，方便前端解析 |
| `fota -apply <zip>` | 校驗並安裝本機封裝 |
| `fota -verify <zip>` | 只校驗，不改動任何位元組 |
| `fota -rollback` | 用備份回滾 |
| `fota -set <k> <v>` | 寫入設定 |
| `fota -g <k>` | 讀取設定 |
| `fota -conf <path>` | 指定設定檔（也可用環境變數 `OTA_INI`） |

守護模式的作業檔 `<work_dir>/job` 內容一行：

```
update             檢查 + 下載 + 安裝
check              只檢查
apply /path/x.zip  安裝本機封裝
```

供外部觸發器使用（排程、按鍵、上位機指令皆可），處理完自動刪除。

---

## 設定

預設 `/etc/ota.ini`，可用 `-conf` 或 `OTA_INI` 覆蓋。

```ini
[ota]
fota_enable       = 1

# ① 簡單模式：直接給完整根位址
server_url        = https://raw.githubusercontent.com/user/repo/main/Upgrade_Example/personal
backup_server_url = https://cdn.jsdelivr.net/gh/user/repo@main/Upgrade_Example/personal

# ② 分離式：server_url 為空時用下面四個欄位組出位址
HOST_FIELD        = ota.example.com
UP_SERVER_PORT    = 8080
URI_FIELD         = /ota/firmware
UP_SERVER_NAME    = ota.example.com

zip_password      =
token             =
work_dir          = /tmp/ota
model             =
```

| 鍵 | 說明 |
|---|---|
| `fota_enable` | `1`/`0`，自動升級總開關。`0` 時 `-c`/`-d` 直接拒絕（`-apply` 仍可用，供產線／售後） |
| `server_url` | 升級伺服器根位址，底下要有 `latest.json` 與固件包 |
| `backup_server_url` | 備用伺服器，主伺服器取不到時自動改用，**下載也走命中的那一台** |
| `HOST_FIELD` / `UP_SERVER_PORT` / `URI_FIELD` | 分離式：主機、連接埠（預設 80）、路徑前綴 |
| `UP_SERVER_NAME` | 分離式：非空時作為 HTTP `Host:` 標頭（虛擬主機） |
| `zip_password` | 封裝解壓密碼（AES-256 容器，見下） |
| `asset_prefix` | 包名前綴，選用；留空（預設）不校驗 |
| `token` | 私有源權杖（選用） |
| `work_dir` | 暫存目錄，**必須可寫，最好 tmpfs** |
| `model` | 機型識別，非空時與包內 `manifest.route` 比對 |

位址優先順序：

```
server_url / backup_server_url 有值  ->  直接使用
否則 HOST_FIELD 有值                 ->  http://HOST_FIELD[:UP_SERVER_PORT]URI_FIELD
否則                                 ->  報錯（-c 回傳 2）
```

狀態檔寫在設定檔同目錄：`ota.status`、`ota.ver`。

### 封裝解密

裝置的 `unzip` 大多**不支援 `-P`**（BusyBox 只有 `[-lnopq]`），所以密碼不靠 zip 內建加密，
而是把整個 zip 用 **AES-256-CBC** 包一層，`fota` 解開後再交給 `unzip`。

```sh
openssl enc -aes-256-cbc -md sha256 -salt -in pkg.zip -out pkg.zip.enc -pass pass:你的密碼
```

> `-md sha256` 必須明確指定：openssl 1.0 預設 md5、1.1+ 預設 sha256，不寫清楚兩邊解不開。

---

## 伺服器約定

只需要兩樣東西，靜態託管即可：

```
<server_url>/latest.json    版本 + 更新說明（幾 KB，檢查更新不必拉整個封裝）
<server_url>/<file>         封裝本體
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

| 欄位 | 說明 |
|---|---|
| `ver` | 版本。比對取字串裡**最後一個 `V<數字>`**，所以 `V92`、`v92.1`、`SZ50-V510-AC886-V92` 都可用 |
| `date` | 發佈日期，供 UI 顯示 |
| `notes` | 更新說明，`\n` 分行，升級頁直接呈現 |
| `file` | 封裝檔名，相對於 `server_url` |
| `sha256` / `size` | 整包雜湊與大小 |

### 分級升級（`via`）

```json
{
  "ver": "V95",
  "via": { "ver": "V93", "file": "SZ50-Air-V93-xxxx.zip", "sha256": "…", "size": 123 }
}
```

裝置在 V88 看到 V95 且 `via: V93`，因為 93 > 88，本輪先裝 **V93**，下一輪再升 V95。
`via` 可嵌套（`V95 -> V93 -> V90`），fota 由外往內走，取**最後一個仍高於本機版本**的步驟。

---

## 封裝格式

```
manifest.json      schema／版本／機型／reboot／restart[]／files[]
start-ota.sh       安裝腳本
data/...           安裝到 /mnt/data/...
system/...         安裝到 /...            （例：system/usr/bin/fota -> /usr/bin/fota）
```

`manifest.json`：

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

`route` 在兩邊都有值時與 `model` 比對，因此 AX1200 不會誤裝 AC886 的封裝。

### start-ota.sh 契約

`fota` 交過來一個目錄，內含 `filelist.txt`（每行 `path|sha256|mode`）與解壓後的檔案樹，
並以環境變數傳入 `OTA_VER`、`OTA_ROUTE`、`OTA_REBOOT`、`OTA_RESTART`。

內附腳本的做法：備份到 tmpfs → 若含 `system/` 條目則把 `/` 重新掛載為可寫 →
`cp … .new` / `chmod` / `sync` / `mv -f` → 複驗 → 重啟服務或重新開機。

> 切勿就地覆蓋執行中的二進位檔：先 `cp` 成 `.new`、`chmod`、`sync`，再 `mv -f`
> （rename 是原子操作）。這是把嵌入式裝置搞成磚最常見的一種方式。

---

## 用 GitHub 當升級伺服器

把封裝放在 `Upgrade_Example/personal/`，`server_url` 指到
`https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal`，
發新版本就是提交一個新 zip 加更新後的 `latest.json`。

兩個實務提醒：

- **檔名帶內容雜湊**（`SZ50-Air-V92-<sha8>.zip`）。`raw.githubusercontent.com` 會依檔名快取數分鐘，
  同名換內容會讓裝置下載到舊的位元組。
- 中國大陸網路常連不上 `raw.githubusercontent.com`，內建備援是 jsDelivr 鏡像
  `https://cdn.jsdelivr.net/gh/<user>/<repo>@main/...`。

---

## 安全性

- 安裝前逐一比對 `manifest.json` 的 sha256，不符即中止。
- 封裝本體目前只依賴傳輸，解壓後才驗每個檔案；若要更嚴謹，請比對 `latest.json` 的 `sha256`。
- **尚未實作簽章**。若威脅模型包含惡意升級伺服器，請對 `latest.json` 加簽並在程式中內嵌公鑰驗簽。
- 沒有 `manifest.json` 的壓縮檔一律拒絕。

## 授權

MIT，詳見 [LICENSE](LICENSE)。
