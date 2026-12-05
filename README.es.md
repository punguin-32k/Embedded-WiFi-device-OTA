[English](README.md) | [简体中文](README.zh-CN.md) | [繁體中文](README.zh-TW.md) | [日本語](README.ja.md) | [한국어](README.ko.md) | [Deutsch](README.de.md) | [Français](README.fr.md) | **Español** | [Русский](README.ru.md)

---

# Embedded-WiFi-device-OTA

Un cliente OTA pequeño para dispositivos Linux embebidos / WiFi. Solo **comprueba, descarga y verifica**;
la instalación real la hace un script `start-ota.sh` incluido en el paquete.

No está atado a ningún producto: cambia el dispositivo o la estrategia de instalación y el binario sigue igual.

- Un solo proceso, sin dependencias externas (solo `curl` y `unzip` en el sistema)
- SHA-256 propio (sin enlazar OpenSSL)
- Configuración en `.ini`
- Licencia MIT

---

## Qué hace / qué no hace

```
fota (este programa)                   paquete de actualización (zip)
├─ lee el .ini (URL del servidor)     ├─ manifest.json   versión / modelo / lista de archivos
├─ descarga latest.json y compara     ├─ start-ota.sh    el script que instala de verdad
├─ descarga el paquete a tmpfs        └─ data/ system/   los archivos a instalar
├─ lo descomprime
├─ valida manifest.json (esquema)
├─ verifica el sha256 de cada archivo
├─ escribe filelist.txt
└─ ejecuta `sh start-ota.sh <dir>`   ← punto de entrega
```

**Nunca reemplaza un archivo por sí mismo.** Copia de seguridad, reemplazo atómico y reinicio de
servicios están en `start-ota.sh`, porque rutas, nombres de servicio y reglas de rollback cambian
en cada producto.

La ventaja es directa: corregir la lógica de instalación solo requiere un paquete nuevo,
no volver a flashear el binario `fota`.

---

## Inicio rápido

```sh
# 1. compilar
make                             # nativo
make CROSS=aarch64-linux-gnu-    # compilación cruzada (estático recomendado)

# 2. configurar el servidor (paquetes en Upgrade_Example/personal/)
./fota -set server_url https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal
./fota -v                        # comprobar

# 3. usar
./fota -c                        # buscar actualización
./fota -d                        # descargar e instalar
./fota -status                   # ver estado
./fota -rollback                 # revertir
```

---

## Línea de comandos

| Comando | Función |
|---|---|
| `fota` | Modo demonio: revisa `<work_dir>/job` cada 5 s (para un supervisor) |
| `fota -h` | Ayuda |
| `fota -v` | Información de versión (binario / firmware / servidor / ruta de config) |
| `fota -c` | Comprobar (código: 0 hay actualización / 1 al día / 2 sin configurar / 3 error de red / 4 paquete inválido) |
| `fota -d` | Descargar e instalar |
| `fota -status` | Estado en líneas `KEY=VALUE`, fácil de parsear |
| `fota -apply <zip>` | Verificar e instalar un paquete local |
| `fota -verify <zip>` | Solo verificar, no modifica nada |
| `fota -rollback` | Revertir con la copia de seguridad |
| `fota -set <k> <v>` | Escribir configuración |
| `fota -g <k>` | Leer configuración |
| `fota -conf <path>` | Archivo de configuración alternativo (o `OTA_INI`) |

El archivo de trabajo `<work_dir>/job` contiene una línea:

```
update              comprobar + descargar + instalar
check               solo comprobar
apply /path/x.zip   instalar paquete local
```

Se borra tras procesarlo.

---

## Configuración

Por defecto `/etc/ota.ini`, sustituible con `-conf` o `OTA_INI`.

```ini
[ota]
fota_enable       = 1

# ① modo simple: URL base completa
server_url        = https://raw.githubusercontent.com/user/repo/main/Upgrade_Example/personal
backup_server_url = https://cdn.jsdelivr.net/gh/user/repo@main/Upgrade_Example/personal

# ② modo separado: se usa cuando server_url está vacío
HOST_FIELD        = ota.example.com
UP_SERVER_PORT    = 8080
URI_FIELD         = /ota/firmware
UP_SERVER_NAME    = ota.example.com

zip_password      =
token             =
work_dir          = /tmp/ota
model             =
```

| Clave | Significado |
|---|---|
| `fota_enable` | `1`/`0`, interruptor general. Con `0`, `-c`/`-d` se rechazan (`-apply` sigue para producción) |
| `server_url` | URL base; debe contener `latest.json` y los paquetes |
| `backup_server_url` | Servidor de respaldo, se usa si falla el primario. **La descarga sigue al servidor que respondió** |
| `HOST_FIELD` / `UP_SERVER_PORT` / `URI_FIELD` | modo separado: host, puerto (80 por defecto), prefijo de ruta |
| `UP_SERVER_NAME` | modo separado: cabecera HTTP `Host:` (hosts virtuales) |
| `zip_password` | contraseña del paquete (contenedor AES-256, ver abajo) |
| `asset_prefix` | prefijo opcional de nombre; vacío = sin comprobación |
| `token` | token opcional para servidores privados |
| `work_dir` | directorio temporal, **escribible, preferiblemente tmpfs** |
| `model` | identificador de modelo, comparado con `manifest.route` |

Prioridad de la dirección:

```
server_url / backup_server_url definido -> se usa tal cual
si no, HOST_FIELD definido              -> http://HOST_FIELD[:UP_SERVER_PORT]URI_FIELD
si no                                   -> error (-c devuelve 2)
```

Archivos de estado junto a la configuración: `ota.status`, `ota.ver`.

### Descifrado del paquete

Muchos `unzip` embebidos **no admiten `-P`** (BusyBox solo `[-lnopq]`). Por eso el zip completo se
envuelve en **AES-256-CBC** y `fota` lo descifra antes de llamar a `unzip`.

```sh
openssl enc -aes-256-cbc -md sha256 -salt -in pkg.zip -out pkg.zip.enc -pass pass:secreto
```

> `-md sha256` debe indicarse explícitamente (openssl 1.0 usa md5 por defecto, 1.1+ sha256).

---

## Contrato del servidor

Solo hacen falta dos cosas, servidas de forma estática:

```
<server_url>/latest.json    versión + notas (unos KB, no hace falta el paquete para comprobar)
<server_url>/<file>         el paquete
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

| Campo | Significado |
|---|---|
| `ver` | Versión. La comparación usa el **último `V<número>`**, así que `V92`, `v92.1` o `SZ50-V510-AC886-V92` funcionan |
| `date` | Fecha de publicación para la UI |
| `notes` | Notas de versión, separadas por `\n`, se muestran en la página de actualización |
| `file` | Nombre del paquete relativo a `server_url` |
| `sha256` / `size` | hash y tamaño del paquete completo |

### Actualizaciones por etapas (`via`)

```json
{
  "ver": "V95",
  "via": { "ver": "V93", "file": "SZ50-Air-V93-xxxx.zip", "sha256": "…", "size": 123 }
}
```

Un equipo en V88 ve V95 con `via: V93`; como 93 > 88, instala **V93 primero** y en la siguiente
comprobación pasa a V95. `via` puede anidarse (`V95 -> V93 -> V90`): fota recorre hacia dentro y elige
**la última etapa aún más nueva que la local**.

---

## Formato del paquete

```
manifest.json      esquema / versión / modelo / reboot / restart[] / files[]
start-ota.sh       el instalador
data/...           se instala en /mnt/data/...
system/...         se instala en /...            (ej. system/usr/bin/fota -> /usr/bin/fota)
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

`route` se compara con `model` cuando existe: un AX1200 no instala un paquete de AC886.

### Contrato de start-ota.sh

`fota` entrega un directorio con `filelist.txt` (`ruta|sha256|mode` por línea) y el árbol extraído,
y define `OTA_VER`, `OTA_ROUTE`, `OTA_REBOOT`, `OTA_RESTART`.

El script incluido: copia a tmpfs → remonta `/` en escritura si hay entradas `system/` →
`cp … .new` / `chmod` / `sync` / `mv -f` → re-verifica → reinicia servicios o el equipo.

> Nunca sobrescribas un binario en ejecución: copia a `.new`, `chmod`, `sync` y luego `mv -f`
> (el rename es atómico). Es la causa más común de dejar un equipo embebido inservible.

---

## GitHub como servidor de actualizaciones

Pon los paquetes en `Upgrade_Example/personal/`, apunta `server_url` a
`https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal` y publica
confirmando un zip nuevo y un `latest.json` actualizado.

Dos avisos prácticos:

- **Nombra los paquetes con el hash del contenido** (`SZ50-Air-V92-<sha8>.zip`). `raw.githubusercontent.com`
  cachea por nombre unos minutos; reutilizar el nombre hace que los equipos bajen bytes antiguos.
- En China continental `raw.githubusercontent.com` suele ser inaccesible; el respaldo integrado es el
  espejo jsDelivr `https://cdn.jsdelivr.net/gh/<user>/<repo>@main/...`.

---

## Seguridad

- Cada archivo se verifica contra `manifest.json` **antes** de instalar; cualquier diferencia aborta.
- El paquete se verifica tras extraerlo, archivo por archivo; para más rigor compara también el
  `sha256` de `latest.json`.
- **Sin firma todavía.** Si un servidor hostil está en tu modelo de amenaza, firma `latest.json`
  y verifícalo con una clave pública embebida.
- Un zip sin `manifest.json` se rechaza.

## Licencia

MIT, ver [LICENSE](LICENSE).
