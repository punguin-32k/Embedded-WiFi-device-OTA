#define _GNU_SOURCE
/* main.c -- 命令分发与守护模式
 *
 * 项目：Embedded-WiFi-device-OTA
 * 一个不绑定具体产品的 OTA 客户端：负责检查/下载/校验，安装交给包内 start-ota.sh。
 */
#include "cli.h"
#include "ota.h"
#include "util.h"
#include "ini.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>

static const char *pick_conf(const cli_t *cli)
{
    const char *env;

    if (cli->conf && cli->conf[0]) return cli->conf;
    env = getenv("OTA_INI");
    if (env && env[0]) return env;
    return NULL;                 /* 交给 ota_ctx_init 用编译期默认值 */
}

static int cmd_version(ota_ctx_t *c)
{
    char local[64];

    ota_ver_read(c, local, sizeof(local));
    printf("fota          %s\n", OTA_VER_STR);
    printf("firmware      %s\n", local);
    {
        char b0[512], b1[512];
        if (ota_base_url(c, 0, b0, sizeof(b0)) == 0) printf("server        %s\n", b0);
        else printf("server        (未配置)\n");
        if (ota_base_url(c, 1, b1, sizeof(b1)) == 0) printf("backup        %s\n", b1);
        if (c->up_server_name[0]) printf("host_header   %s\n", c->up_server_name);
        if (!c->enabled) printf("note          fota_enable=0（自动升级已关闭）\n");
    }
    printf("config        %s\n", c->conf_path);
    printf("work_dir      %s\n", c->work_dir);
    return 0;
}

static int cmd_check(ota_ctx_t *c)
{
    char ver[64], file[256], base[512];
    int rc = ota_check(c, ver, sizeof(ver), file, sizeof(file), base, sizeof(base));

    if (rc == 0) {
        printf("new_ver=%s\nfile=%s\nserver=%s\n", ver, file, base);
    }
    return rc;
}

/* -set 写完要立刻能读回，所以单独走 ini_set 而不是全量重写 */
static int cmd_set(ota_ctx_t *c, const char *key, const char *val)
{
    mkdir_p(c->dir);
    if (ini_set(c->conf_path, key, val) != 0) {
        ERR("写配置失败：%s", c->conf_path);
        return 1;
    }
    LOG("%s = %s", key, val);
    return 0;
}

static int cmd_get(ota_ctx_t *c, const char *key)
{
    ini_t ini;
    const char *v;

    if (ini_load(&ini, c->conf_path) != 0) return 1;
    v = ini_get(&ini, key, NULL);
    if (v) printf("%s\n", v);
    ini_free(&ini);
    return v ? 0 : 2;
}

/* ---------------------------------------------------------------- 守护 */
/* 作业文件：<work_dir>/job，内容一行：
 *     update            检查+下载+安装
 *     check             只检查
 *     apply <zip>       安装本地包
 * 处理完即删除。给"外部触发器"（定时器、按键、上位机）用。 */
static void handle_job(ota_ctx_t *c)
{
    char p[800], *b, cmd[512];

    snprintf(p, sizeof(p), "%s/job", c->work_dir);
    b = slurp(p, NULL);
    if (!b) return;
    unlink(p);

    snprintf(cmd, sizeof(cmd), "%s", b);
    free(b);
    cmd[strcspn(cmd, "\r\n")] = 0;
    if (!cmd[0]) return;
    LOG("job: %s", cmd);

    if (!strncmp(cmd, "apply ", 6)) {
        ota_apply(c, cmd + 6, 0);
    } else if (!strcmp(cmd, "update")) {
        ota_update(c);
    } else if (!strcmp(cmd, "check")) {
        char v[64], f[256], b[512];
        ota_check(c, v, sizeof(v), f, sizeof(f), b, sizeof(b));
    } else {
        ERR("未知作业：%s", cmd);
    }
}

static int run_daemon(ota_ctx_t *c)
{
    char lockp[800];
    int lfd;

    signal(SIGPIPE, SIG_IGN);

    /* 单实例：被多个 supervisor 同时拉起时只保留一个 */
    snprintf(lockp, sizeof(lockp), "%s/.fota.lock", c->work_dir);
    mkdir_p(c->work_dir);
    /* ★★ O_CLOEXEC 不能省：不设的话，守护进程 fork 出来的 curl / start-ota.sh
       会把这个 fd 一起继承。daemon 一旦被 kill，孩子还抱着锁，
       下次启动直接"已有实例在运行，退出" —— 而 work_dir 在 tmpfs，
       只能重启整机才恢复（R106 实测踩到）。 */
    lfd = open(lockp, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
    if (lfd >= 0 && flock(lfd, LOCK_EX | LOCK_NB) != 0) {
        LOG("已有实例在运行，退出");
        return 0;
    }

    LOG("daemon start (pid %d)", (int)getpid());
    for (;;) {
        /* 每轮重读配置：网页改了 server_url / 间隔，不用重启守护就生效 */
        ota_ctx_reload(c);
        handle_job(c);

        if (ota_due(c)) {
            ota_mark_checked(c);
            if (c->auto_apply) {
                LOG("定时检测：自动升级");
                ota_update(c);
            } else {
                char v[64], f[256], b[512];
                int rc = ota_check(c, v, sizeof(v), f, sizeof(f), b, sizeof(b));
                if (rc == 0) ota_write_status(c, "update_available", v, "found");
            }
        }
        sleep(5);
    }
    return 0;
}

int main(int argc, char **argv)
{
    cli_t cli;
    ota_ctx_t ctx;
    int rc;

    if (cli_parse(argc, argv, &cli) != 0) return 2;
    if (cli.cmd == CMD_HELP) { cli_usage(); return 0; }

    ota_ctx_init(&ctx, pick_conf(&cli));

    switch (cli.cmd) {
    case CMD_VERSION:  return cmd_version(&ctx);
    case CMD_CHECK:    return cmd_check(&ctx);
    case CMD_DOWNLOAD: return ota_update(&ctx);
    case CMD_STATUS:   ota_status(&ctx); return 0;
    case CMD_APPLY:    return ota_apply(&ctx, cli.arg1, 0);
    case CMD_VERIFY:   return ota_apply(&ctx, cli.arg1, 1);
    case CMD_ROLLBACK: return ota_rollback(&ctx);
    case CMD_SET:      return cmd_set(&ctx, cli.arg1, cli.arg2);
    case CMD_GET:      return cmd_get(&ctx, cli.arg1);
    case CMD_DAEMON:
    default:
        rc = run_daemon(&ctx);
        return rc;
    }
    (void)rc;
    return 0;
}
