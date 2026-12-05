# Upgrade_Example —— 用 GitHub 仓库当升级服务器

这个目录就是**升级服务器的根目录**。设备上的 `server_url` 直接指到这里：

```
https://raw.githubusercontent.com/punguin-32k/Embedded-WiFi-device-OTA/main/Upgrade_Example
```

## 目录内容

| 路径 | 作用 |
|---|---|
| `latest.json` / `demo-ota-v1.zip` | 示例：不加密的包 |
| `personal/latest.json` / `personal/demo-ota-v3.zip.enc` | 示例：**加密包**（密码 `sz50test`），放自己的固件就放这个目录 |
| `src/` | 示例包的源文件，`make_package.py` 从这里打包 |

> 自己的固件建议放 `personal/` 子目录，`server_url` 指到
> `.../Upgrade_Example/personal`，这样示例包和正式包互不干扰。

## 发一个新版本 = 三步

```sh
# 1. 改 src/ 里的东西，重新打包
python3 tools/make_package.py --ver v2 \
    --src Upgrade_Example/src --out Upgrade_Example/demo-ota-v2.zip

# 2. 按它打印的 JSON 改 latest.json（ver / file / sha256 / size）

# 3. 提交
git add Upgrade_Example && git commit -m "ota: v2" && git push
```

设备端下一次 `fota -c` 就会看到 `v2`。

## 为什么放源码树里

- 不花钱，不用建 CDN
- commit 历史就是版本记录，谁在什么时候发了什么包一目了然
- 缺点：仓库公开则固件也公开；`raw.githubusercontent.com` 在国内可能连不上，
  需要设备能直连或者你自己做一层反代

## 换别的托管也行

`server_url` 只要是个能出静态文件的地址就可以，`latest.json` 加包，没有别的要求：

```
https://your.domain/ota/            （自己 nginx）
https://github.com/u/r/releases/download/v2/    （Releases，注意 asset 名要匹配 asset_prefix）
https://oss.example.com/firmware/   （对象存储）
```

`fota` 不关心域名，只按 `<server_url>/latest.json` 和 `<server_url>/<file>` 拼路径。

---

## latest.json 格式（版本与更新说明不在压缩包里）

设备只拉这个几 KB 的清单就能判断要不要更新，**不需要先下载整包**。

```json
{
  "ver": "SZ50-Air-V93",          // 最新版本号（fota 取字符串里最后一个 V<数字> 比较）
  "date": "2026-12-08",           // 发布日期
  "notes": "V93\n1. ...\n2. ...",  // 更新内容，\n 分行，升级页直接显示
  "file": "SZ50-Air-V93.zip",     // 包名（相对 server_url）
  "sha256": "…",                  // 整包 sha256
  "size": 40030312,               // 字节数
  "via": {                        // ★ 可选：分级升级（必须先装这一版）
    "ver": "SZ50-Air-V91",
    "date": "2026-12-06",
    "notes": "V91\n分级升级的中间版本",
    "file": "SZ50-Air-V91.zip",
    "sha256": "…",
    "size": 39000000
  }
}
```

### 分级升级（via）怎么走

```
设备 V88  ->  清单最新 V93，via = V91
           ->  fota 发现 V91 > V88，本轮装 V91（用 via 的 file/notes）
           ->  装完本地变 V91
           ->  下一轮（15 分钟后）再比：V93 > V91，装 V93
```

- `via` 可以**嵌套**（V93 -> V91 -> V88），fota 从外往里走，取"最后一个仍高于本地"的
- 中间版本没有单独的 notes 时，自动沿用主条目的
- 不需要分级时，直接删掉 `via` 字段即可

### 备用源

主源 `raw.githubusercontent.com` 在国内部分网络（实测电信）会直接超时；
fota 内置备用源 `cdn.jsdelivr.net/gh/...`（实测 1.4 秒）。主源失败自动切，无需配置。
