[English](README.md) | [简体中文](README.zh-CN.md) | [繁體中文](README.zh-TW.md) | [日本語](README.ja.md) | [한국어](README.ko.md) | **Deutsch** | [Français](README.fr.md) | [Español](README.es.md) | [Русский](README.ru.md)

---

# Embedded-WiFi-device-OTA

Ein kleiner OTA-Client für eingebettete Linux-/WLAN-Geräte. Er **prüft, lädt herunter und verifiziert** –
die eigentliche Installation übernimmt ein `start-ota.sh`-Skript aus dem Paket.

Nicht an ein Produkt gebunden: anderes Gerät, andere Installationsstrategie – das Binary bleibt gleich.

- Ein Prozess, keine Fremdbibliotheken (nur `curl` und `unzip` im System)
- SHA-256 selbst implementiert (keine OpenSSL-Bindung)
- Konfiguration per `.ini`
- MIT-Lizenz

---

## Was es tut / nicht tut

```
fota (dieses Programm)                 Upgrade-Paket (zip)
├─ liest die .ini (Server-URL)        ├─ manifest.json   Version / Modell / Dateiliste
├─ lädt latest.json, vergleicht       ├─ start-ota.sh    installiert tatsächlich
├─ lädt das Paket nach tmpfs          └─ data/ system/   die zu installierenden Dateien
├─ entpackt es
├─ prüft manifest.json (Schema)
├─ prüft sha256 jeder Datei
├─ schreibt filelist.txt
└─ ruft `sh start-ota.sh <dir>`   ← Übergabepunkt
```

**Es ersetzt niemals selbst eine Datei.** Backup, atomarer Austausch und Dienst-Neustarts stehen
in `start-ota.sh`, weil Pfade, Dienstnamen und Rollback-Regeln je Produkt verschieden sind.

Der Vorteil: Installationslogik ändern heißt nur ein neues Paket veröffentlichen – kein neues `fota`-Binary.

---

## Schnellstart

```sh
# 1. bauen
make                             # nativ
make CROSS=aarch64-linux-gnu-    # cross-kompilieren (statisch empfohlen)

# 2. Server setzen (Pakete liegen unter Upgrade_Example/personal/)
./fota -set server_url https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal
./fota -v                        # prüfen

# 3. benutzen
./fota -c                        # nach Updates suchen
./fota -d                        # herunterladen und installieren
./fota -status                   # Status anzeigen
./fota -rollback                 # zurückrollen
```

---

## Kommandozeile

| Befehl | Zweck |
|---|---|
| `fota` | Daemon: prüft alle 5 s `<work_dir>/job` (für Supervisoren) |
| `fota -h` | Hilfe |
| `fota -v` | Versionsinfo (Binary / Firmware / Server / Konfigurationspfad) |
| `fota -c` | Prüfen (Exit: 0 Update da / 1 aktuell / 2 nicht konfiguriert / 3 Netzfehler / 4 Paketfehler) |
| `fota -d` | Herunterladen und installieren |
| `fota -status` | Status als `KEY=VALUE`-Zeilen |
| `fota -apply <zip>` | lokales Paket prüfen und installieren |
| `fota -verify <zip>` | nur prüfen, ändert nichts |
| `fota -rollback` | aus dem Backup zurückrollen |
| `fota -set <k> <v>` | Konfiguration schreiben |
| `fota -g <k>` | Konfiguration lesen |
| `fota -conf <path>` | Konfigurationsdatei wählen (oder `OTA_INI`) |

Die Job-Datei `<work_dir>/job` enthält eine Zeile:

```
update              prüfen + laden + installieren
check               nur prüfen
apply /path/x.zip   lokales Paket installieren
```

Nach der Verarbeitung wird sie gelöscht.

---

## Konfiguration

Standard `/etc/ota.ini`, überschreibbar mit `-conf` oder `OTA_INI`.

```ini
[ota]
fota_enable       = 1

# ① einfacher Modus: vollständige Basis-URL
server_url        = https://raw.githubusercontent.com/user/repo/main/Upgrade_Example/personal
backup_server_url = https://cdn.jsdelivr.net/gh/user/repo@main/Upgrade_Example/personal

# ② getrennter Modus: genutzt, wenn server_url leer ist
HOST_FIELD        = ota.example.com
UP_SERVER_PORT    = 8080
URI_FIELD         = /ota/firmware
UP_SERVER_NAME    = ota.example.com

zip_password      =
token             =
work_dir          = /tmp/ota
model             =
```

| Schlüssel | Bedeutung |
|---|---|
| `fota_enable` | `1`/`0`, Hauptschalter. Bei `0` verweigern `-c`/`-d` (für die Produktion bleibt `-apply`) |
| `server_url` | Basis-URL; darunter `latest.json` und die Pakete |
| `backup_server_url` | Ausweichserver, automatisch bei Fehler des primären. **Der Download nutzt den antwortenden Server** |
| `HOST_FIELD` / `UP_SERVER_PORT` / `URI_FIELD` | getrennter Modus: Host, Port (Standard 80), Pfadpräfix |
| `UP_SERVER_NAME` | getrennter Modus: HTTP-`Host:`-Header (virtuelle Hosts) |
| `zip_password` | Paketpasswort (AES-256-Container, siehe unten) |
| `asset_prefix` | optionales Namenspräfix; leer = keine Prüfung |
| `token` | optionales Token für private Server |
| `work_dir` | Temporärverzeichnis, **beschreibbar, möglichst tmpfs** |
| `model` | Modell-ID, wird mit `manifest.route` verglichen |

Priorität der Adresse:

```
server_url / backup_server_url gesetzt -> direkt verwenden
sonst HOST_FIELD gesetzt              -> http://HOST_FIELD[:UP_SERVER_PORT]URI_FIELD
sonst                                 -> Fehler (-c liefert 2)
```

Statusdateien liegen neben der Konfiguration: `ota.status`, `ota.ver`.

### Paket entschlüsseln

Viele `unzip`-Builds unterstützen **kein `-P`** (BusyBox nur `[-lnopq]`). Deshalb wird das ganze Zip mit
**AES-256-CBC** umhüllt und von `fota` vor dem Entpacken entschlüsselt.

```sh
openssl enc -aes-256-cbc -md sha256 -salt -in pkg.zip -out pkg.zip.enc -pass pass:geheim
```

> `-md sha256` immer angeben (openssl 1.0 nutzt md5, 1.1+ sha256 als Standard).

---

## Server-Vertrag

Statisch werden nur zwei Dinge gebraucht:

```
<server_url>/latest.json    Version + Änderungen (wenige KB, Prüfung ohne Paketdownload)
<server_url>/<file>         das Paket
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

| Feld | Bedeutung |
|---|---|
| `ver` | Version. Verglichen wird das **letzte `V<Zahl>`**, daher funktionieren `V92`, `v92.1`, `SZ50-V510-AC886-V92` |
| `date` | Veröffentlichungsdatum für die UI |
| `notes` | Änderungen, `\n`-getrennt, wird auf der Upgrade-Seite angezeigt |
| `file` | Paketname relativ zu `server_url` |
| `sha256` / `size` | Hash und Größe des Gesamtpakets |

### Stufenweise Upgrades (`via`)

```json
{
  "ver": "V95",
  "via": { "ver": "V93", "file": "SZ50-Air-V93-xxxx.zip", "sha256": "…", "size": 123 }
}
```

Ein Gerät auf V88 sieht V95 mit `via: V93`; da 93 > 88, wird zuerst **V93** installiert,
beim nächsten Prüflauf dann V95. `via` darf verschachtelt sein (`V95 -> V93 -> V90`);
fota geht nach innen und wählt die **letzte Stufe, die noch neuer als lokal ist**.

---

## Paketformat

```
manifest.json      Schema / Version / Modell / reboot / restart[] / files[]
start-ota.sh       Installer
data/...           nach /mnt/data/...
system/...         nach /...            (z. B. system/usr/bin/fota -> /usr/bin/fota)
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

`route` wird bei gesetztem `model` verglichen – ein AX1200 installiert kein AC886-Paket.

### start-ota.sh-Vertrag

`fota` übergibt ein Verzeichnis mit `filelist.txt` (`pfad|sha256|mode` je Zeile) und dem entpackten Baum,
und setzt `OTA_VER`, `OTA_ROUTE`, `OTA_REBOOT`, `OTA_RESTART`.

Das mitgelieferte Skript: Backup nach tmpfs → bei `system/`-Einträgen `/` rw remounten →
`cp … .new` / `chmod` / `sync` / `mv -f` → Nachprüfung → Dienste neu starten oder Reboot.

> Laufende Binaries niemals direkt überschreiben: erst `.new`, `chmod`, `sync`, dann `mv -f`
> (rename ist atomar). Das ist die häufigste Ursache für gebrickte Embedded-Geräte.

---

## GitHub als Update-Server

Pakete unter `Upgrade_Example/personal/` ablegen, `server_url` auf
`https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal` zeigen lassen –
eine neue Version ist ein neues Zip plus aktualisierte `latest.json`.

Zwei Praxishinweise:

- **Dateinamen mit Inhalts-Hash** (`SZ50-Air-V92-<sha8>.zip`). `raw.githubusercontent.com` cached
  einige Minuten pro Name; gleicher Name bedeutet sonst alte Bytes für die Geräte.
- In Festlandchina ist `raw.githubusercontent.com` oft nicht erreichbar; eingebauter Fallback ist der
  jsDelivr-Spiegel `https://cdn.jsdelivr.net/gh/<user>/<repo>@main/...`.

---

## Sicherheit

- Jede Datei wird **vor** der Installation gegen `manifest.json` geprüft; Abweichung bricht ab.
- Das Paket selbst wird nach dem Entpacken dateiweise geprüft; für mehr Strenge zusätzlich
  `sha256` aus `latest.json` vergleichen.
- **Noch keine Signatur.** Wer bösartige Update-Server im Bedrohungsmodell hat, sollte `latest.json`
  signieren und mit einem eingebetteten Public Key prüfen.
- Zips ohne `manifest.json` werden abgelehnt.

## Lizenz

MIT, siehe [LICENSE](LICENSE).
