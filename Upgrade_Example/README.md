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
