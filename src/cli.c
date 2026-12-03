#include "cli.h"
#include "ota.h"

#include <stdio.h>
#include <string.h>

void cli_usage(void)
{
    printf(
"Embedded-WiFi-device-OTA  fota %s\n"
"\n"
"用法:\n"
"  fota                        守护模式（被 supervisor 拉起时用）\n"
"  fota -h | --help            显示本帮助\n"
"  fota -v                     版本信息（程序 / 当前固件 / 服务器）\n"
"  fota -c                     检查更新\n"
"  fota -d                     下载并安装（有新版本才动）\n"
"  fota -status                打印状态（KEY=VALUE）\n"
"  fota -apply <zip>           校验并安装本地包\n"
"  fota -verify <zip>          只校验，不改动任何文件\n"
"  fota -rollback              用上次安装前的备份回滚\n"
"  fota -set <key> <value>     写入配置（如 -set server_url http://...）\n"
"  fota -g <key>               读取配置\n"
"  fota -conf <path>           指定配置文件（默认 %s，也可用环境变量 OTA_INI）\n"
"\n"
"配置项:\n"
"  fota_enable    1/0，自动升级总开关（0 时 -c/-d 直接拒绝）\n"
"  server_url     升级服务器根地址（下面要有 latest.json 与固件包）\n"
"  backup_server_url  备用服务器，主服务器失败时自动重试\n"
"  -- 分离式服务器（server_url 为空时启用）--\n"
"  HOST_FIELD     主机（IP 或域名）\n"
"  UP_SERVER_PORT 端口，默认 80\n"
"  URI_FIELD      路径前缀，如 /ota/firmware\n"
"  UP_SERVER_NAME 非空时作为 HTTP Host 头（虚拟主机/按域名分流）\n"
"  -- 其它 --\n"
"  zip_password   升级包解压密码（AES-256 容器）\n"
"  asset_prefix   固件包文件名前缀（可选，默认不校验）\n"
"  token          私有源需要的令牌（可选）\n"
"  work_dir       临时目录，必须可写，建议 tmpfs（默认 /tmp/ota）\n"
"  model          机型标识；非空时与包内 manifest 的 route 比对\n"
"\n"
"远端约定:\n"
"  <server_url>/latest.json   {\"ver\":\"v2\",\"file\":\"demo-ota-v2.zip\",\"sha256\":\"…\"}\n"
"  <server_url>/<file>        固件包（zip，内含 manifest.json + start-ota.sh + data/）\n",
    OTA_VER_STR, OTA_CONF_PATH);
}

int cli_parse(int argc, char **argv, cli_t *out)
{
    int i;

    memset(out, 0, sizeof *out);
    out->cmd = CMD_DAEMON;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (!strcmp(a, "-h") || !strcmp(a, "--help") || !strcmp(a, "help")) {
            out->cmd = CMD_HELP;
            return 0;
        }
        if (!strcmp(a, "-v") || !strcmp(a, "--version")) {
            out->cmd = CMD_VERSION;
            return 0;
        }
        if (!strcmp(a, "-c") || !strcmp(a, "--check")) {
            out->cmd = CMD_CHECK;
            continue;
        }
        if (!strcmp(a, "-d") || !strcmp(a, "--download") || !strcmp(a, "-u") || !strcmp(a, "--update")) {
            out->cmd = CMD_DOWNLOAD;
            continue;
        }
        if (!strcmp(a, "-status")) {
            out->cmd = CMD_STATUS;
            continue;
        }
        if (!strcmp(a, "-rollback")) {
            out->cmd = CMD_ROLLBACK;
            continue;
        }
        if (!strcmp(a, "-apply")) {
            out->cmd = CMD_APPLY;
            if (i + 1 >= argc) { fprintf(stderr, "-apply 需要一个 zip 路径\n"); return 1; }
            out->arg1 = argv[++i];
            continue;
        }
        if (!strcmp(a, "-verify")) {
            out->cmd = CMD_VERIFY;
            if (i + 1 >= argc) { fprintf(stderr, "-verify 需要一个 zip 路径\n"); return 1; }
            out->arg1 = argv[++i];
            continue;
        }
        if (!strcmp(a, "-set")) {
            out->cmd = CMD_SET;
            if (i + 2 >= argc) { fprintf(stderr, "-set 需要 key 和 value\n"); return 1; }
            out->arg1 = argv[++i];
            out->arg2 = argv[++i];
            continue;
        }
        if (!strcmp(a, "-g") || !strcmp(a, "-get")) {
            out->cmd = CMD_GET;
            if (i + 1 >= argc) { fprintf(stderr, "-g 需要一个 key\n"); return 1; }
            out->arg1 = argv[++i];
            continue;
        }
        if (!strcmp(a, "-conf")) {
            if (i + 1 >= argc) { fprintf(stderr, "-conf 需要一个路径\n"); return 1; }
            out->conf = argv[++i];
            continue;
        }

        fprintf(stderr, "未知参数: %s（用 -h 看用法）\n", a);
        return 1;
    }
    return 0;
}
