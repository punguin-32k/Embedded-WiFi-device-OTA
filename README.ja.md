[English](README.md) | [简体中文](README.zh-CN.md) | [繁體中文](README.zh-TW.md) | **日本語** | [한국어](README.ko.md) | [Deutsch](README.de.md) | [Français](README.fr.md) | [Español](README.es.md) | [Русский](README.ru.md)

---

# Embedded-WiFi-device-OTA

組み込み Linux / WiFi デバイス向けの小さな OTA クライアントです。**確認・ダウンロード・検証**だけを行い、
実際のインストールはパッケージ内の `start-ota.sh` に委ねます。

特定の製品に縛られません。デバイスが変わっても、インストール方式が変わっても、
パッケージ内のスクリプトを差し替えるだけで、バイナリは再ビルド不要です。

- 単一プロセス、サードパーティ依存なし（システムに `curl` と `unzip` があれば動作）
- SHA-256 を自前実装（OpenSSL にリンクしません）
- `.ini` で設定
- MIT ライセンス

---

## やること / やらないこと

```
fota（本体）                          アップグレードパッケージ（zip）
├─ .ini からサーバー URL を取得       ├─ manifest.json   バージョン／機種／ファイル一覧
├─ latest.json を取得して比較         ├─ start-ota.sh    実際にインストールするスクリプト
├─ パッケージを tmpfs に保存          └─ data/ system/   配置するファイル群
├─ 展開
├─ manifest.json を検証（スキーマ）
├─ 各ファイルの sha256 を検証
├─ filelist.txt を生成
└─ `sh start-ota.sh <展開先>` を実行 ← 引き渡し点
```

**本体はファイルを一切置き換えません。** バックアップ、アトミックな置換、サービスの再起動といった
「危険な操作」はすべて `start-ota.sh` 側にあります。製品ごとにパス・サービス名・ロールバック方針が
違うからです。

利点は明快で、インストール処理の修正は新しいパッケージを配るだけで済み、`fota` の再書き込みは不要です。

---

## クイックスタート

```sh
# 1. ビルド
make                             # ホスト上
make CROSS=aarch64-linux-gnu-    # クロスコンパイル（静的推奨）

# 2. サーバー設定（パッケージは Upgrade_Example/personal/ に置く）
./fota -set server_url https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal
./fota -v                        # 設定確認

# 3. 実行
./fota -c                        # 更新確認
./fota -d                        # ダウンロードしてインストール
./fota -status                   # 状態表示
./fota -rollback                 # ロールバック
```

---

## コマンド一覧

| コマンド | 内容 |
|---|---|
| `fota` | デーモンモード：`<work_dir>/job` を 5 秒ごとに監視（supervisor 向け） |
| `fota -h` | ヘルプ |
| `fota -v` | バージョン情報（本体／現在のファームウェア／サーバー／設定パス） |
| `fota -c` | 更新確認（終了コード：0 更新あり／1 最新／2 未設定／3 通信エラー／4 パッケージ不正） |
| `fota -d` | ダウンロードとインストール（確認＋取得＋導入） |
| `fota -status` | `KEY=VALUE` 形式で出力（UI での解析向け） |
| `fota -apply <zip>` | ローカルパッケージを検証してインストール |
| `fota -verify <zip>` | 検証のみ（1 バイトも変更しません） |
| `fota -rollback` | バックアップから戻す |
| `fota -set <k> <v>` | 設定を書き込む |
| `fota -g <k>` | 設定を読む |
| `fota -conf <path>` | 設定ファイルを指定（環境変数 `OTA_INI` も可） |

デーモンモードのジョブファイル `<work_dir>/job` は 1 行：

```
update             確認＋取得＋インストール
check              確認のみ
apply /path/x.zip  ローカルパッケージを導入
```

外部トリガー（cron、ボタン、上位機からの指示など）に使えます。処理後に自動削除されます。

---

## 設定

既定は `/etc/ota.ini`。`-conf` または `OTA_INI` で上書きできます。

```ini
[ota]
fota_enable       = 1

# ① シンプル：完全なベース URL を指定
server_url        = https://raw.githubusercontent.com/user/repo/main/Upgrade_Example/personal
backup_server_url = https://cdn.jsdelivr.net/gh/user/repo@main/Upgrade_Example/personal

# ② 分離指定：server_url が空のときに以下の 4 項目から URL を組み立て
HOST_FIELD        = ota.example.com
UP_SERVER_PORT    = 8080
URI_FIELD         = /ota/firmware
UP_SERVER_NAME    = ota.example.com

zip_password      =
token             =
work_dir          = /tmp/ota
model             =
```

| キー | 説明 |
|---|---|
| `fota_enable` | `1`/`0`。`0` では `-c`/`-d` を拒否（`-apply` は生産ライン向けに有効なまま） |
| `server_url` | ベース URL。直下に `latest.json` とパッケージが必要 |
| `backup_server_url` | 予備サーバー。主系が失敗すると自動で切り替え、**ダウンロードも応答した側で行う** |
| `HOST_FIELD` / `UP_SERVER_PORT` / `URI_FIELD` | 分離指定：ホスト、ポート（既定 80）、パス接頭辞 |
| `UP_SERVER_NAME` | 分離指定：HTTP `Host:` ヘッダー（バーチャルホスト） |
| `zip_password` | パッケージのパスワード（AES-256 コンテナ、後述） |
| `asset_prefix` | パッケージ名の接頭辞（任意、空なら検査しない） |
| `token` | プライベートサーバー用トークン（任意） |
| `work_dir` | 一時ディレクトリ。**書き込み可能で、できれば tmpfs** |
| `model` | 機種 ID。設定時は `manifest.route` と比較 |

URL の優先順位：

```
server_url / backup_server_url があれば -> それをそのまま使用
なければ HOST_FIELD があれば            -> http://HOST_FIELD[:UP_SERVER_PORT]URI_FIELD
どちらも無ければ                        -> エラー（-c は 2 を返す）
```

状態ファイルは設定と同じディレクトリ：`ota.status`、`ota.ver`。

### パッケージの復号

多くの機器の `unzip` は **`-P` 非対応**（BusyBox は `[-lnopq]` のみ）なので、
zip の暗号化は使いません。zip 全体を **AES-256-CBC** で包み、`fota` が復号してから `unzip` に渡します。

```sh
openssl enc -aes-256-cbc -md sha256 -salt -in pkg.zip -out pkg.zip.enc -pass pass:secret
```

> `-md sha256` は必ず明示してください（openssl 1.0 は md5、1.1+ は sha256 が既定）。

---

## サーバー側の取り決め

静的に置くのは 2 つだけです：

```
<server_url>/latest.json    バージョンと更新内容（数 KB。確認だけなら本体不要）
<server_url>/<file>         パッケージ本体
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

| フィールド | 説明 |
|---|---|
| `ver` | バージョン。比較は**最後の `V<数字>`** を使うため `V92`、`v92.1`、`SZ50-V510-AC886-V92` のいずれも可 |
| `date` | リリース日（UI 表示用） |
| `notes` | 更新内容。`\n` 区切りでアップグレード画面に表示 |
| `file` | パッケージ名（`server_url` からの相対） |
| `sha256` / `size` | パッケージ全体のハッシュとサイズ |

### 段階的アップグレード（`via`）

```json
{
  "ver": "V95",
  "via": { "ver": "V93", "file": "SZ50-Air-V93-xxxx.zip", "sha256": "…", "size": 123 }
}
```

V88 の端末は V95 と `via: V93` を見ると、93 > 88 なので**まず V93** を導入し、
次回の確認で V95 に進みます。`via` は入れ子にでき（`V95 -> V93 -> V90`）、
fota は内側へ辿りながら**ローカルより新しい最後の段**を選びます。

---

## パッケージ形式

```
manifest.json      schema／バージョン／機種／reboot／restart[]／files[]
start-ota.sh       インストーラー
data/...           /mnt/data/... に配置
system/...         /... に配置            （例：system/usr/bin/fota -> /usr/bin/fota）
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

`route` と `model` が両方ある場合は比較され、AX1200 が AC886 用パッケージを誤って入れません。

### start-ota.sh の契約

`fota` は `filelist.txt`（1 行 `path|sha256|mode`）と展開済みツリーを含むディレクトリを渡し、
環境変数 `OTA_VER`、`OTA_ROUTE`、`OTA_REBOOT`、`OTA_RESTART` を設定します。

同梱スクリプトの動作：tmpfs にバックアップ → `system/` がある場合は `/` を書き込み可に再マウント →
`cp … .new` / `chmod` / `sync` / `mv -f` → 再検証 → サービス再起動または再起動。

> 実行中のバイナリを直接上書きしないでください。`.new` にコピー → `chmod` → `sync` → `mv -f`
> （rename はアトミック）。組み込み機器を文鎮化する最も一般的な原因です。

---

## GitHub をアップグレードサーバーにする

パッケージを `Upgrade_Example/personal/` に置き、`server_url` を
`https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal` に向けます。
新バージョンの公開は、新しい zip と更新した `latest.json` をコミットするだけです。

実務上の注意：

- **ファイル名に内容ハッシュを入れる**（`SZ50-Air-V92-<sha8>.zip`）。
  `raw.githubusercontent.com` は名前単位で数分キャッシュするため、同名で差し替えると古い中身が配られます。
- 中国本土では `raw.githubusercontent.com` に到達できないことが多く、組み込みの予備として
  jsDelivr ミラー `https://cdn.jsdelivr.net/gh/<user>/<repo>@main/...` を使用します。

---

## セキュリティ

- インストール前に `manifest.json` の sha256 と全ファイルを照合し、不一致なら中止します。
- パッケージ本体は展開後に各ファイルを検証します。より厳密にしたい場合は `latest.json` の
  `sha256` も照合してください。
- **署名は未実装**です。悪意ある更新サーバーを想定するなら、`latest.json` に署名を付け、
  本体に埋め込んだ公開鍵で検証する仕組みを追加してください。
- `manifest.json` の無い zip は拒否します。

## ライセンス

MIT。[LICENSE](LICENSE) を参照。
