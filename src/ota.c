#define _GNU_SOURCE
#include "ota.h"
#include "util.h"
#include "ini.h"
#include "json.h"
#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/statvfs.h>
#include <sys/wait.h>

#ifndef OTA_CONF_PATH
#define OTA_CONF_PATH "/etc/ota.ini"
#endif

#define MAXFILES 8192

typedef struct {
    char path[512];
    char sha[65];
    char mode[8];
    long size;
} fent_t;

static fent_t g_f[MAXFILES];
static int    g_nf;
static char   g_ver[64], g_route[24], g_restart[256];
static int    g_reboot;

/* ------------------------------------------------------------ 路径 */
static void paths(ota_ctx_t *c, const char *name, char *out, size_t cap)
{
    snprintf(out, cap, "%s%s", c->dir, name);
}

/* ------------------------------------------------------------ 配置 */
static void ctx_defaults(ota_ctx_t *c)
{
    snprintf(c->work_dir, sizeof(c->work_dir), "/tmp/ota");
    c->server_url[0] = 0;
    /* 默认不校验前缀：latest.json 里已经明确写了 file 名，
       前缀只在"服务器目录里堆了很多包、想额外兜一道"时才用 */
    c->asset_prefix[0] = 0;
    c->token[0] = 0;
    c->model[0] = 0;
}

void ota_ctx_reload(ota_ctx_t *c)
{
    ini_t ini;
    const char *v;

    ctx_defaults(c);
    if (ini_load(&ini, c->conf_path) != 0) return;

    if ((v = ini_get(&ini, "server_url", NULL)) && v[0])
        snprintf(c->server_url, sizeof(c->server_url), "%s", v);
    if ((v = ini_get(&ini, "asset_prefix", NULL)) && v[0])
        snprintf(c->asset_prefix, sizeof(c->asset_prefix), "%s", v);
    if ((v = ini_get(&ini, "token", NULL)) && v[0])
        snprintf(c->token, sizeof(c->token), "%s", v);
    if ((v = ini_get(&ini, "work_dir", NULL)) && v[0])
        snprintf(c->work_dir, sizeof(c->work_dir), "%s", v);
    if ((v = ini_get(&ini, "model", NULL)) && v[0])
        snprintf(c->model, sizeof(c->model), "%s", v);
    ini_free(&ini);

    /* 顺手去掉 server_url 结尾的 /，拼路径时就不用到处判断 */
    {
        size_t n = strlen(c->server_url);
        while (n > 0 && c->server_url[n - 1] == '/') c->server_url[--n] = 0;
    }
}

void ota_ctx_init(ota_ctx_t *c, const char *path)
{
    memset(c, 0, sizeof *c);
    snprintf(c->conf_path, sizeof(c->conf_path), "%s", path ? path : OTA_CONF_PATH);
    dir_of(c->conf_path, c->dir, sizeof(c->dir));
    ota_ctx_reload(c);
    mkdir_p(c->work_dir);
}

/* ------------------------------------------------------------ 版本 */
/* 只比第一段数字：v82 / v83 / 2024.1 这类都能用 */
int ota_version_gt(const char *a, const char *b)
{
    const char *pa = a, *pb = b;

    while (*pa && !isdigit((unsigned char)*pa)) pa++;
    while (*pb && !isdigit((unsigned char)*pb)) pb++;
    return atoi(pa) > atoi(pb);
}

void ota_ver_read(ota_ctx_t *c, char *out, int cap)
{
    char p[600];
    char *b;

    paths(c, "ota.ver", p, sizeof(p));
    out[0] = 0;
    b = slurp(p, NULL);
    if (!b) { snprintf(out, cap, "unknown"); return; }
    snprintf(out, cap, "%s", b);
    out[strcspn(out, "\r\n")] = 0;
    free(b);
    if (!out[0]) snprintf(out, cap, "unknown");
}

static void ver_write(ota_ctx_t *c, const char *ver)
{
    char p[600];
    char buf[128];

    paths(c, "ota.ver", p, sizeof(p));
    snprintf(buf, sizeof(buf), "%s\n", ver);
    write_file_atomic(p, buf, (long)strlen(buf));
}

void ota_write_status(ota_ctx_t *c, const char *state, const char *ver, const char *msg)
{
    char p[600], buf[512];

    paths(c, "ota.status", p, sizeof(p));
    snprintf(buf, sizeof(buf),
             "state=%s\nver=%s\nts=%ld\nmsg=%s\n",
             state, ver ? ver : "", (long)time(NULL), msg ? msg : "");
    write_file_atomic(p, buf, (long)strlen(buf));
}

/* ------------------------------------------------------------ 检查更新 */
/* 远端约定：<server_url>/latest.json
 *   {"ver":"v1","file":"demo-ota-v1.zip","sha256":"…","size":1234} */
int ota_check(ota_ctx_t *c, char *new_ver, int vercap, char *file, int filecap)
{
    char url[1024], idx[600], local[64];
    char fv[64], fs[256];        /* ★ 必须先拷出来：json_free 之后原指针就悬空了 */
    char *txt;
    jval *root;

    if (new_ver) new_ver[0] = 0;
    if (file) file[0] = 0;
    if (!c->server_url[0]) {
        ERR("未配置 server_url（用 -set server_url <地址> 设置）");
        return 2;
    }

    snprintf(url, sizeof(url), "%s/latest.json", c->server_url);
    snprintf(idx, sizeof(idx), "%s/latest.json", c->work_dir);
    LOG("检查 %s", url);

    txt = net_get_text(url, c->token);
    if (!txt) {
        char e[200];
        net_last_error(e, sizeof(e));
        ERR("取 latest.json 失败：%s", e[0] ? e : "无响应");
        return 3;
    }
    if (write_file_atomic(idx, txt, (long)strlen(txt)) != 0) { free(txt); return 3; }

    root = json_parse(txt);
    free(txt);
    if (!root || root->t != J_OBJ) {
        ERR("latest.json 不是合法 JSON");
        json_free(root);
        return 4;
    }
    snprintf(fv, sizeof(fv), "%s", json_str(root, "ver", ""));
    snprintf(fs, sizeof(fs), "%s", json_str(root, "file", ""));

    if (!fv[0] || !fs[0]) {
        ERR("latest.json 缺 ver/file");
        json_free(root);
        return 4;
    }
    if (c->asset_prefix[0] && strncmp(fs, c->asset_prefix, strlen(c->asset_prefix))) {
        ERR("包名 %s 不符合前缀 %s", fs, c->asset_prefix);
        json_free(root);
        return 4;
    }
    json_free(root);

    if (new_ver) snprintf(new_ver, vercap, "%s", fv);
    if (file) snprintf(file, filecap, "%s", fs);

    ota_ver_read(c, local, sizeof(local));
    LOG("远端 %s / 本地 %s", fv, local);
    if (!strcmp(local, "unknown") || ota_version_gt(fv, local)) {
        LOG("发现新版本");
        return 0;
    }
    LOG("已是最新");
    return 1;
}

/* ------------------------------------------------------------ 包校验 */
/* 只做安全性校验，不规定前缀 —— 装到哪由包内 start-ota.sh 决定 */
static int rel_ok(const char *rel)
{
    if (!rel[0] || rel[0] == '/') return 0;
    if (strstr(rel, "..")) return 0;
    return 1;
}

static int load_manifest(const char *zipdir, char *err, int errcap)
{
    char p[800];
    char *txt;
    jval *root, *files, *f;

    g_nf = 0; g_ver[0] = 0; g_route[0] = 0; g_restart[0] = 0; g_reboot = 0;
    snprintf(p, sizeof(p), "%s/manifest.json", zipdir);

    txt = slurp(p, NULL);
    if (!txt) { snprintf(err, errcap, "包里缺 manifest.json"); return -1; }

    root = json_parse(txt);
    free(txt);
    if (!root || root->t != J_OBJ) { snprintf(err, errcap, "manifest.json 不是合法 JSON"); json_free(root); return -1; }
    if (!json_get(root, "schema")) { snprintf(err, errcap, "manifest 缺 schema"); json_free(root); return -1; }

    snprintf(g_ver, sizeof(g_ver), "%s", json_str(root, "ver", ""));
    snprintf(g_route, sizeof(g_route), "%s", json_str(root, "route", "any"));
    g_reboot = json_bool(root, "reboot", 0);
    {
        jval *rs = json_get(root, "restart"), *it;
        if (rs && rs->t == J_ARR) {
            for (it = rs->child; it; it = it->next) {
                if (it->t != J_STR) continue;
                if (g_restart[0])
                    strncat(g_restart, ",", sizeof(g_restart) - strlen(g_restart) - 1);
                strncat(g_restart, it->s, sizeof(g_restart) - strlen(g_restart) - 1);
            }
        }
    }
    if (!g_ver[0]) { snprintf(err, errcap, "manifest 缺 ver"); json_free(root); return -1; }

    files = json_get(root, "files");
    if (!files || files->t != J_ARR || !files->child) {
        snprintf(err, errcap, "manifest 的 files 为空");
        json_free(root);
        return -1;
    }
    for (f = files->child; f; f = f->next) {
        const char *pp, *hh, *mm;
        if (f->t != J_OBJ) continue;
        pp = json_str(f, "path", NULL);
        hh = json_str(f, "sha256", NULL);
        mm = json_str(f, "mode", "644");
        if (!pp || !hh || strlen(hh) != 64) {
            snprintf(err, errcap, "manifest 里有非法条目（path/sha256）");
            json_free(root);
            return -1;
        }
        if (!rel_ok(pp)) { snprintf(err, errcap, "非法路径：%s", pp); json_free(root); return -1; }
        if (g_nf >= MAXFILES) { snprintf(err, errcap, "文件条目过多"); json_free(root); return -1; }
        snprintf(g_f[g_nf].path, sizeof(g_f[g_nf].path), "%s", pp);
        snprintf(g_f[g_nf].sha, sizeof(g_f[g_nf].sha), "%s", hh);
        snprintf(g_f[g_nf].mode, sizeof(g_f[g_nf].mode), "%s", mm);
        g_f[g_nf].size = (long)json_num(f, "size", 0);
        g_nf++;
    }
    json_free(root);
    if (!g_nf) { snprintf(err, errcap, "manifest 的 files 为空"); return -1; }
    return 0;
}

static int verify_stage(const char *dir, char *err, int errcap)
{
    int i, bad = 0;
    char p[1024], hex[65];

    for (i = 0; i < g_nf; i++) {
        snprintf(p, sizeof(p), "%s/%s", dir, g_f[i].path);
        if (sha256_file(p, hex) != 0) {
            snprintf(err, errcap, "包内缺文件：%s", g_f[i].path);
            return -1;
        }
        if (strcmp(hex, g_f[i].sha)) {
            snprintf(err, errcap, "sha256 不符：%s", g_f[i].path);
            bad++;
        }
    }
    return bad ? -1 : 0;
}

static int write_filelist(const char *stage)
{
    char p[800];
    FILE *f;
    int i;

    snprintf(p, sizeof(p), "%s/filelist.txt", stage);
    f = fopen(p, "w");
    if (!f) return -1;
    for (i = 0; i < g_nf; i++) fprintf(f, "%s|%s|%s\n", g_f[i].path, g_f[i].sha, g_f[i].mode);
    fclose(f);
    return 0;
}

/* ------------------------------------------------------------ 安装 */
int ota_apply(ota_ctx_t *c, const char *zip, int dry)
{
    char stage[700], cmd[1200], err[256] = "";
    struct stat st;

    if (!zip || !zip[0]) { ERR("没指定 zip"); return 1; }
    if (stat(zip, &st) != 0) { ERR("找不到包：%s", zip); ota_write_status(c, "fail", "", "zip not found"); return 1; }
    {
        char m[3] = {0};
        FILE *f = fopen(zip, "rb");
        if (!f || fread(m, 1, 2, f) != 2) { if (f) fclose(f); ERR("读不了包"); return 1; }
        fclose(f);
        if (strcmp(m, "PK")) { ERR("不是 zip：%s", zip); ota_write_status(c, "fail", "", "not a zip"); return 1; }
    }

    snprintf(stage, sizeof(stage), "%s/stage", c->work_dir);
    mkdir_p(c->work_dir);
    LOG("解压到 %s", stage);
    snprintf(cmd, sizeof(cmd),
             "rm -rf '%s' && mkdir -p '%s' && unzip -o -q '%s' -d '%s' 2>%s/unzip.err",
             stage, stage, zip, stage, c->work_dir);
    if (system(cmd) != 0) {
        char *e = slurp("/tmp/ota_unzip.err", NULL);
        char ep[800];
        snprintf(ep, sizeof(ep), "%s/unzip.err", c->work_dir);
        free(e);
        e = slurp(ep, NULL);
        ERR("解压失败：%s", e ? e : "?");
        free(e);
        ota_write_status(c, "fail", "", "unzip failed");
        return 1;
    }

    if (load_manifest(stage, err, sizeof(err)) != 0) {
        ERR("manifest 校验失败：%s", err);
        ota_write_status(c, "fail", "", err);
        return 1;
    }
    LOG("包版本=%s 机型=%s 文件数=%d reboot=%d", g_ver, g_route, g_nf, g_reboot);

    if (c->model[0] && strcmp(g_route, "any") && strcmp(g_route, c->model)) {
        ERR("机型不匹配：包=%s 设备=%s", g_route, c->model);
        ota_write_status(c, "fail", g_ver, "model mismatch");
        return 1;
    }
    if (verify_stage(stage, err, sizeof(err)) != 0) {
        ERR("文件校验失败：%s", err);
        ota_write_status(c, "fail", g_ver, err);
        return 1;
    }
    LOG("manifest + %d 个文件校验通过", g_nf);

    if (write_filelist(stage) != 0) { ERR("写 filelist 失败"); return 1; }
    if (dry) { LOG("只校验，未改动任何文件"); return 0; }

    {
        char sh[800];
        snprintf(sh, sizeof(sh), "%s/start-ota.sh", stage);
        if (!file_exists(sh)) {
            ERR("包里没有 start-ota.sh，拒绝安装");
            ota_write_status(c, "fail", g_ver, "no start-ota.sh");
            return 1;
        }
    }

    LOG("交给 start-ota.sh 安装…");
    snprintf(cmd, sizeof(cmd),
             "cd '%s' && OTA_VER='%s' OTA_ROUTE='%s' OTA_REBOOT='%d' OTA_RESTART='%s' "
             "sh start-ota.sh '%s' 2>&1",
             stage, g_ver, g_route, g_reboot, g_restart, stage);
    {
        int rc = system(cmd);
        int code = (rc != -1 && WIFEXITED(rc)) ? WEXITSTATUS(rc) : -1;
        if (code != 0) {
            ERR("start-ota.sh 返回 %d", code);
            ota_write_status(c, "fail", g_ver, "start-ota.sh failed");
            return 1;
        }
    }

    ver_write(c, g_ver);
    ota_write_status(c, "ok", g_ver, "installed");
    LOG("安装完成：%s", g_ver);

    if (g_reboot) {
        LOG("按包要求重启…");
        sync();
        (void)!system("( sleep 2; reboot ) &");
    }
    return 0;
}

int ota_update(ota_ctx_t *c)
{
    char ver[64], file[256], url[1200], zip[800], err[256];

    {
        int rc = ota_check(c, ver, sizeof(ver), file, sizeof(file));
        if (rc != 0) return rc;              /* 1=已最新 2/3/4=错误 */
    }
    snprintf(url, sizeof(url), "%s/%s", c->server_url, file);
    snprintf(zip, sizeof(zip), "%s/%s", c->work_dir, file);

    ota_write_status(c, "downloading", ver, "start");
    LOG("下载 %s", url);
    if (net_download(url, c->token, zip, NULL, err, sizeof(err)) != 0) {
        ERR("下载失败：%s", err);
        ota_write_status(c, "fail", ver, err);
        return 5;
    }
    ota_write_status(c, "installing", ver, "downloaded");
    return ota_apply(c, zip, 0);
}

int ota_rollback(ota_ctx_t *c)
{
    char bak[800];

    snprintf(bak, sizeof(bak), "%s/rollback.tgz", c->work_dir);
    if (!file_exists(bak)) {
        ERR("没有回滚备份（%s）", bak);
        return 1;
    }
    LOG("回滚中…");
    {
        char cmd[900];
        snprintf(cmd, sizeof(cmd), "tar xzf '%s' -C /", bak);
        if (system(cmd) != 0) { ERR("回滚失败"); return 1; }
    }
    sync();
    LOG("回滚完成，建议重启");
    ota_write_status(c, "rolled-back", "", "rollback ok");
    return 0;
}

void ota_status(ota_ctx_t *c)
{
    char p[600], line[256], local[64];
    FILE *f;
    struct statvfs vfs;

    paths(c, "ota.status", p, sizeof(p));
    f = fopen(p, "r");
    if (f) {
        while (fgets(line, sizeof(line), f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (line[0]) puts(line);
        }
        fclose(f);
    } else {
        puts("state=idle");
        puts("ver=");
    }
    printf("server=%s\n", c->server_url[0] ? c->server_url : "");
    printf("model=%s\n", c->model[0] ? c->model : "");
    ota_ver_read(c, local, sizeof(local));
    printf("local_ver=%s\n", local);
    if (statvfs(c->work_dir, &vfs) == 0)
        printf("free_work_kb=%ld\n", (long)(vfs.f_bavail * vfs.f_frsize / 1024));
    else
        puts("free_work_kb=0");
}
