[English](README.md) | [简体中文](README.zh-CN.md) | [繁體中文](README.zh-TW.md) | [日本語](README.ja.md) | [한국어](README.ko.md) | [Deutsch](README.de.md) | **Français** | [Español](README.es.md) | [Русский](README.ru.md)

---

# Embedded-WiFi-device-OTA

Un petit client OTA pour appareils Linux embarqués / WiFi. Il **vérifie, télécharge et valide** ;
l'installation réelle est confiée à un script `start-ota.sh` fourni dans le paquet.

Aucun lien avec un produit précis : changez d'appareil ou de stratégie d'installation,
le binaire reste le même.

- Un seul processus, aucune dépendance tierce (seulement `curl` et `unzip` sur le système)
- SHA-256 implémenté en interne (pas de liaison OpenSSL)
- Configuration au format `.ini`
- Licence MIT

---

## Ce qu'il fait / ne fait pas

```
fota (ce programme)                    paquet de mise à jour (zip)
├─ lit le .ini (URL du serveur)       ├─ manifest.json   version / modèle / liste de fichiers
├─ télécharge latest.json, compare    ├─ start-ota.sh    le script qui installe vraiment
├─ télécharge le paquet vers tmpfs    └─ data/ system/   les fichiers à installer
├─ le décompresse
├─ valide manifest.json (schéma)
├─ vérifie le sha256 de chaque fichier
├─ écrit filelist.txt
└─ lance `sh start-ota.sh <dir>`   ← point de passage
```

**Il ne remplace jamais un fichier lui-même.** Sauvegarde, remplacement atomique et redémarrage
des services sont dans `start-ota.sh`, car les chemins, noms de services et règles de rollback
diffèrent d'un produit à l'autre.

L'avantage est direct : corriger la logique d'installation ne demande qu'un nouveau paquet,
pas de reflasher le binaire `fota`.

---

## Démarrage rapide

```sh
# 1. compiler
make                             # natif
make CROSS=aarch64-linux-gnu-    # compilation croisée (statique conseillé)

# 2. configurer le serveur (paquets sous Upgrade_Example/personal/)
./fota -set server_url https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal
./fota -v                        # vérifier

# 3. utiliser
./fota -c                        # chercher une mise à jour
./fota -d                        # télécharger et installer
./fota -status                   # afficher l'état
./fota -rollback                 # revenir en arrière
```

---

## Ligne de commande

| Commande | Rôle |
|---|---|
| `fota` | Mode démon : lit `<work_dir>/job` toutes les 5 s (pour un superviseur) |
| `fota -h` | Aide |
| `fota -v` | Infos version (binaire / firmware / serveur / chemin de config) |
| `fota -c` | Vérifier (code : 0 mise à jour / 1 à jour / 2 non configuré / 3 erreur réseau / 4 paquet invalide) |
| `fota -d` | Télécharger et installer |
| `fota -status` | État en lignes `KEY=VALUE`, facile à parser côté UI |
| `fota -apply <zip>` | Vérifier et installer un paquet local |
| `fota -verify <zip>` | Vérifier seulement, ne modifie rien |
| `fota -rollback` | Revenir via la sauvegarde |
| `fota -set <k> <v>` | Écrire une clé de config |
| `fota -g <k>` | Lire une clé |
| `fota -conf <path>` | Fichier de config dédié (ou variable `OTA_INI`) |

Le fichier de travail `<work_dir>/job` contient une ligne :

```
update              vérifier + télécharger + installer
check               vérifier seulement
apply /path/x.zip   installer un paquet local
```

Il est supprimé après traitement.

---

## Configuration

Par défaut `/etc/ota.ini`, surchargeable par `-conf` ou `OTA_INI`.

```ini
[ota]
fota_enable       = 1

# ① mode simple : URL de base complète
server_url        = https://raw.githubusercontent.com/user/repo/main/Upgrade_Example/personal
backup_server_url = https://cdn.jsdelivr.net/gh/user/repo@main/Upgrade_Example/personal

# ② mode séparé : utilisé si server_url est vide
HOST_FIELD        = ota.example.com
UP_SERVER_PORT    = 8080
URI_FIELD         = /ota/firmware
UP_SERVER_NAME    = ota.example.com

zip_password      =
token             =
work_dir          = /tmp/ota
model             =
```

| Clé | Rôle |
|---|---|
| `fota_enable` | `1`/`0`, interrupteur principal. À `0`, `-c`/`-d` refusent (`-apply` reste utile en production) |
| `server_url` | URL de base ; doit contenir `latest.json` et les paquets |
| `backup_server_url` | Serveur de secours, utilisé automatiquement en cas d'échec. **Le téléchargement suit le serveur qui a répondu** |
| `HOST_FIELD` / `UP_SERVER_PORT` / `URI_FIELD` | mode séparé : hôte, port (80 par défaut), préfixe de chemin |
| `UP_SERVER_NAME` | mode séparé : en-tête HTTP `Host:` (hôtes virtuels) |
| `zip_password` | mot de passe du paquet (conteneur AES-256, voir plus bas) |
| `asset_prefix` | préfixe de nom optionnel ; vide = pas de contrôle |
| `token` | jeton optionnel pour serveur privé |
| `work_dir` | répertoire temporaire, **inscriptible, tmpfs de préférence** |
| `model` | identifiant de modèle, comparé à `manifest.route` |

Priorité de l'adresse :

```
server_url / backup_server_url renseigné -> utilisé tel quel
sinon HOST_FIELD renseigné               -> http://HOST_FIELD[:UP_SERVER_PORT]URI_FIELD
sinon                                    -> erreur (-c renvoie 2)
```

Fichiers d'état à côté de la config : `ota.status`, `ota.ver`.

### Déchiffrement du paquet

La plupart des `unzip` embarqués **ne gèrent pas `-P`** (BusyBox : `[-lnopq]` seulement).
Le zip entier est donc enveloppé en **AES-256-CBC**, déchiffré par `fota` avant `unzip`.

```sh
openssl enc -aes-256-cbc -md sha256 -salt -in pkg.zip -out pkg.zip.enc -pass pass:secret
```

> `-md sha256` doit être explicite (openssl 1.0 = md5 par défaut, 1.1+ = sha256).

---

## Contrat côté serveur

Deux fichiers statiques suffisent :

```
<server_url>/latest.json    version + notes (quelques Ko, pas besoin du paquet pour vérifier)
<server_url>/<file>         le paquet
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

| Champ | Rôle |
|---|---|
| `ver` | Version. La comparaison utilise le **dernier `V<nombre>`**, donc `V92`, `v92.1` ou `SZ50-V510-AC886-V92` fonctionnent |
| `date` | Date de publication affichée par l'UI |
| `notes` | Notes de version, séparées par `\n` |
| `file` | Nom du paquet, relatif à `server_url` |
| `sha256` / `size` | empreinte et taille du paquet |

### Mises à jour par étapes (`via`)

```json
{
  "ver": "V95",
  "via": { "ver": "V93", "file": "SZ50-Air-V93-xxxx.zip", "sha256": "…", "size": 123 }
}
```

Un appareil en V88 voit V95 avec `via: V93` ; comme 93 > 88, il installe **V93 d'abord**,
puis V95 au contrôle suivant. `via` peut être imbriqué (`V95 -> V93 -> V90`) : fota descend
et retient **la dernière étape encore plus récente que le local**.

---

## Format du paquet

```
manifest.json      schéma / version / modèle / reboot / restart[] / files[]
start-ota.sh       l'installeur
data/...           installé dans /mnt/data/...
system/...         installé dans /...            (ex. system/usr/bin/fota -> /usr/bin/fota)
```

`manifest.json` :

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

`route` est comparé à `model` lorsqu'il est défini : un AX1200 n'installe pas un paquet AC886.

### Contrat de start-ota.sh

`fota` passe un répertoire contenant `filelist.txt` (`chemin|sha256|mode` par ligne) et l'arbre extrait,
avec les variables `OTA_VER`, `OTA_ROUTE`, `OTA_REBOOT`, `OTA_RESTART`.

Le script fourni : sauvegarde vers tmpfs → remonte `/` en écriture si des entrées `system/` existent →
`cp … .new` / `chmod` / `sync` / `mv -f` → re-vérification → redémarrage des services ou reboot.

> Ne jamais écraser un binaire en cours d'exécution : copier en `.new`, `chmod`, `sync`, puis `mv -f`
> (le rename est atomique). C'est la cause la plus fréquente d'appareil embarqué briqué.

---

## GitHub comme serveur de mise à jour

Placez les paquets dans `Upgrade_Example/personal/`, pointez `server_url` vers
`https://raw.githubusercontent.com/<user>/<repo>/main/Upgrade_Example/personal` ;
publier revient à committer un nouveau zip et un `latest.json` mis à jour.

Deux conseils pratiques :

- **Nommez les paquets avec un hash de contenu** (`SZ50-Air-V92-<sha8>.zip`). `raw.githubusercontent.com`
  met en cache par nom pendant quelques minutes ; réutiliser un nom fait télécharger l'ancien contenu.
- En Chine continentale, `raw.githubusercontent.com` est souvent inaccessible ; le repli intégré est le
  miroir jsDelivr `https://cdn.jsdelivr.net/gh/<user>/<repo>@main/...`.

---

## Sécurité

- Chaque fichier est vérifié contre `manifest.json` **avant** installation ; toute divergence annule.
- Le paquet lui-même est vérifié après extraction, fichier par fichier ; pour plus de rigueur,
  comparez aussi le `sha256` de `latest.json`.
- **Pas encore de signature.** Si un serveur hostile fait partie du modèle de menace, signez `latest.json`
  et vérifiez avec une clé publique embarquée.
- Un zip sans `manifest.json` est refusé.

## Licence

MIT, voir [LICENSE](LICENSE).
