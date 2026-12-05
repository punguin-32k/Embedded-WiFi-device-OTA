[English](README.md) | [简体中文](README.zh-CN.md) | [繁體中文](README.zh-TW.md) | [日本語](README.ja.md) | **한국어** | [Deutsch](README.de.md) | [Français](README.fr.md) | [Español](README.es.md) | [Русский](README.ru.md)

---

# Embedded-WiFi-device-OTA

임베디드 Linux / WiFi 기기를 위한 작은 OTA 클라이언트입니다. **확인·다운로드·검증**만 담당하고,
실제 설치는 패키지에 포함된 `start-ota.sh`가 수행합니다.

특정 제품에 묶이지 않습니다. 기기가 바뀌어도, 설치 방식이 바뀌어도 패키지 안의 스크립트만 교체하면 되고
바이너리는 다시 빌드할 필요가 없습니다.

- 단일 프로세스, 외부 의존성 없음 (시스템에 `curl`과 `unzip`만 있으면 동작)
- SHA-256 자체 구현 (OpenSSL 링크 없음)
- `.ini` 설정
- MIT 라이선스

---

## 하는 일 / 하지 않는 일

```
fota (본체)                          업그레이드 패키지 (zip)
├─ .ini 에서 서버 URL 읽기          ├─ manifest.json   버전/모델/파일 목록
├─ latest.json 받아 버전 비교        ├─ start-ota.sh    실제 설치 스크립트
├─ 패키지를 tmpfs로 다운로드         └─ data/ system/   설치할 파일들
├─ 압축 해제
├─ manifest.json 검증 (스키마)
├─ 파일별 sha256 검증
├─ filelist.txt 생성
└─ `sh start-ota.sh <해제경로>` 실행 ← 인계 지점
```

**본체는 어떤 파일도 직접 교체하지 않습니다.** 백업, 원자적 교체, 서비스 재시작 같은
"위험한 동작"은 모두 `start-ota.sh`에 있습니다. 제품마다 경로·서비스 이름·롤백 정책이 다르기 때문입니다.

장점은 분명합니다. 설치 로직을 고칠 때 새 패키지만 배포하면 되고, `fota` 바이너리를 다시 심을 필요가 없습니다.

---

## 빠른 시작

```sh
# 1. 빌드
make                             # 호스트
make CROSS=aarch64-linux-gnu-    # 크로스 컴파일 (정적 링크 권장)

# 2. 서버 설정 (패키지는 Upgrade_Example/personal/ 에 둡니다)
./fota -set server_url https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal
./fota -v                        # 설정 확인

# 3. 사용
./fota -c                        # 업데이트 확인
./fota -d                        # 다운로드 후 설치
./fota -status                   # 상태 보기
./fota -rollback                 # 롤백
```

---

## 명령줄

| 명령 | 설명 |
|---|---|
| `fota` | 데몬 모드: `<work_dir>/job`을 5초마다 확인 (supervisor용) |
| `fota -h` | 도움말 |
| `fota -v` | 버전 정보 (본체/현재 펌웨어/서버/설정 경로) |
| `fota -c` | 업데이트 확인 (종료 코드: 0 새 버전 있음 / 1 최신 / 2 미설정 / 3 네트워크 오류 / 4 패키지 오류) |
| `fota -d` | 다운로드 및 설치 (확인 + 다운로드 + 설치) |
| `fota -status` | `KEY=VALUE` 형식으로 출력 (UI 파싱용) |
| `fota -apply <zip>` | 로컬 패키지 검증 후 설치 |
| `fota -verify <zip>` | 검증만 수행, 아무것도 변경하지 않음 |
| `fota -rollback` | 백업으로 되돌리기 |
| `fota -set <k> <v>` | 설정 쓰기 |
| `fota -g <k>` | 설정 읽기 |
| `fota -conf <path>` | 설정 파일 지정 (환경변수 `OTA_INI`도 가능) |

데몬 모드의 작업 파일 `<work_dir>/job`은 한 줄입니다:

```
update              확인 + 다운로드 + 설치
check               확인만
apply /path/x.zip   로컬 패키지 설치
```

외부 트리거(cron, 버튼, 상위 장치 명령 등)에 사용하며, 처리 후 자동 삭제됩니다.

---

## 설정

기본값은 `/etc/ota.ini`이며 `-conf` 또는 `OTA_INI`로 덮어쓸 수 있습니다.

```ini
[ota]
fota_enable       = 1

# ① 단순 모드: 완전한 기본 URL 지정
server_url        = https://raw.githubusercontent.com/user/repo/main/Upgrade_Example/personal
backup_server_url = https://cdn.jsdelivr.net/gh/user/repo@main/Upgrade_Example/personal

# ② 분리 모드: server_url 이 비었을 때 아래 네 항목으로 주소 구성
HOST_FIELD        = ota.example.com
UP_SERVER_PORT    = 8080
URI_FIELD         = /ota/firmware
UP_SERVER_NAME    = ota.example.com

zip_password      =
token             =
work_dir          = /tmp/ota
model             =
```

| 키 | 설명 |
|---|---|
| `fota_enable` | `1`/`0`, 자동 업그레이드 스위치. `0`이면 `-c`/`-d` 거부 (`-apply`는 생산 라인용으로 유지) |
| `server_url` | 기본 URL. 아래에 `latest.json`과 패키지가 있어야 함 |
| `backup_server_url` | 예비 서버. 주 서버 실패 시 자동 전환하며 **다운로드도 응답한 쪽으로 수행** |
| `HOST_FIELD` / `UP_SERVER_PORT` / `URI_FIELD` | 분리 모드: 호스트, 포트(기본 80), 경로 접두사 |
| `UP_SERVER_NAME` | 분리 모드: HTTP `Host:` 헤더 (가상 호스트) |
| `zip_password` | 패키지 비밀번호 (AES-256 컨테이너, 아래 참조) |
| `asset_prefix` | 패키지 이름 접두사 (선택, 비우면 검사 안 함) |
| `token` | 사설 서버용 토큰 (선택) |
| `work_dir` | 임시 디렉터리. **쓰기 가능해야 하며 tmpfs 권장** |
| `model` | 모델 식별자. 설정 시 `manifest.route`와 비교 |

주소 우선순위:

```
server_url / backup_server_url 있음 -> 그대로 사용
없고 HOST_FIELD 있음               -> http://HOST_FIELD[:UP_SERVER_PORT]URI_FIELD
둘 다 없음                         -> 오류 (-c 는 2 반환)
```

상태 파일은 설정과 같은 디렉터리에 생성됩니다: `ota.status`, `ota.ver`.

### 패키지 복호화

대부분의 기기 `unzip`은 **`-P`를 지원하지 않습니다**(BusyBox는 `[-lnopq]`만 지원).
그래서 zip 자체 암호화 대신 zip 전체를 **AES-256-CBC**로 감싸고, `fota`가 복호화한 뒤 `unzip`에 넘깁니다.

```sh
openssl enc -aes-256-cbc -md sha256 -salt -in pkg.zip -out pkg.zip.enc -pass pass:secret
```

> `-md sha256`은 반드시 명시하세요 (openssl 1.0은 md5, 1.1+는 sha256이 기본).

---

## 서버 규약

정적으로 두 가지만 있으면 됩니다:

```
<server_url>/latest.json    버전 + 변경 내용 (수 KB, 확인만 할 때 패키지 불필요)
<server_url>/<file>         패키지 본체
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

| 필드 | 설명 |
|---|---|
| `ver` | 버전. 비교는 문자열의 **마지막 `V<숫자>`** 를 사용하므로 `V92`, `v92.1`, `SZ50-V510-AC886-V92` 모두 가능 |
| `date` | 릴리스 날짜 (UI 표시용) |
| `notes` | 변경 내용, `\n`으로 줄 구분, 업그레이드 화면에 표시 |
| `file` | 패키지 파일명 (`server_url` 기준 상대 경로) |
| `sha256` / `size` | 패키지 전체 해시와 크기 |

### 단계적 업그레이드 (`via`)

```json
{
  "ver": "V95",
  "via": { "ver": "V93", "file": "SZ50-Air-V93-xxxx.zip", "sha256": "…", "size": 123 }
}
```

V88 기기가 V95와 `via: V93`을 보면 93 > 88이므로 **먼저 V93**을 설치하고,
다음 확인에서 V95로 넘어갑니다. `via`는 중첩 가능하며(`V95 -> V93 -> V90`),
fota는 안쪽으로 진행하며 **로컬보다 높은 마지막 단계**를 선택합니다.

---

## 패키지 형식

```
manifest.json      schema/버전/모델/reboot/restart[]/files[]
start-ota.sh       설치 스크립트
data/...           /mnt/data/... 로 설치
system/...         /... 로 설치            (예: system/usr/bin/fota -> /usr/bin/fota)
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

`route`와 `model`이 모두 있으면 비교하므로 AX1200이 AC886 패키지를 잘못 설치하지 않습니다.

### start-ota.sh 계약

`fota`는 `filelist.txt`(한 줄 `path|sha256|mode`)와 압축 해제된 트리를 담은 디렉터리를 넘기고,
환경변수 `OTA_VER`, `OTA_ROUTE`, `OTA_REBOOT`, `OTA_RESTART`를 설정합니다.

동봉 스크립트 동작: tmpfs로 백업 → `system/` 항목이 있으면 `/`를 쓰기 가능으로 재마운트 →
`cp … .new` / `chmod` / `sync` / `mv -f` → 재검증 → 서비스 재시작 또는 재부팅.

> 실행 중인 바이너리를 직접 덮어쓰지 마세요. `.new`로 복사 → `chmod` → `sync` → `mv -f`
> (rename은 원자적). 임베디드 기기를 벽돌로 만드는 가장 흔한 원인입니다.

---

## GitHub를 업그레이드 서버로 사용

패키지를 `Upgrade_Example/personal/`에 두고 `server_url`을
`https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal`로 지정합니다.
새 버전 배포는 새 zip과 갱신된 `latest.json`을 커밋하는 것으로 끝납니다.

실무 팁 두 가지:

- **파일명에 내용 해시를 넣으세요** (`SZ50-Air-V92-<sha8>.zip`).
  `raw.githubusercontent.com`은 이름 기준으로 수 분간 캐시하므로, 같은 이름으로 교체하면 기기가 옛 바이트를 받습니다.
- 중국 본토에서는 `raw.githubusercontent.com` 접속이 자주 실패합니다. 내장 예비 경로로
  jsDelivr 미러 `https://cdn.jsdelivr.net/gh/<user>/<repo>@main/...`를 사용합니다.

---

## 보안

- 설치 전 `manifest.json`의 sha256과 모든 파일을 대조하며, 불일치 시 중단합니다.
- 패키지 자체는 압축 해제 후 파일별로 검증합니다. 더 엄격하게 하려면 `latest.json`의 `sha256`도 확인하세요.
- **서명은 아직 없습니다.** 악의적 업데이트 서버를 위협 모델에 포함한다면 `latest.json`에 서명을 추가하고
  내장 공개키로 검증하는 단계를 넣으세요.
- `manifest.json`이 없는 zip은 거부합니다.

## 라이선스

MIT. [LICENSE](LICENSE) 참조.
