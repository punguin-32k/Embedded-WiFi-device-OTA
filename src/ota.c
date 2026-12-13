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
static long   g_remote_size = 0;      /* 远端包的字节数，下载进度用 */
static void progress_write(ota_ctx_t *c, const char *phase, long done, long total);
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
    c->enabled = 1;
    snprintf(c->scheme, sizeof(c->scheme), "https");
    /* ★★★ 2026-12-06：**默认就指向我们自己的升级仓库**。
       这样 ota.ini 丢了、刚恢复出厂、或者压根没生成过配置的机器，
       fota 起来也能自己检查更新（15 分钟一次、自动装）。
       客户要换仓库：fota -set server_url <新地址> 覆盖即可。 */
    snprintf(c->server_url, sizeof(c->server_url), "%s",
             "https://raw.githubusercontent.com/punguin-32k/Embedded-WiFi-device-OTA/main/Upgrade_Example/personal");
    /* ★ 备用源：jsDelivr 的 GitHub 镜像。实测国内电信网络下
       raw.githubusercontent.com 会直接超时（30 秒 0 字节），而 jsDelivr 1.4 秒就返回；
       代价是 jsDelivr 对 @main 有小时级缓存，新版本可能晚一点可见 —— 可以接受。 */
    snprintf(c->backup_url, sizeof(c->backup_url), "%s",
             "https://cdn.jsdelivr.net/gh/punguin-32k/Embedded-WiFi-device-OTA@main/Upgrade_Example/personal");
    c->interval_min = 15;
    c->auto_apply = 1;
    /* ★ 注意：这里**不能**再写 c->backup_url[0]=0 —— 会把上面设置的 jsDelivr
       备用源清掉（踩过一次：二进制里有字符串，运行时却是空，主源挂了也不切）。 */
    c->up_server_name[0] = 0;
    c->host_field[0] = 0;
    c->up_server_port = strcmp(c->scheme, "https") ? 80 : 443;
    c->uri_field[0] = 0;
    c->zip_password[0] = 0;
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
    if ((v = ini_get(&ini, "SCHEME", NULL)) && v[0])
        snprintf(c->scheme, sizeof(c->scheme), "%s", v);
    if ((v = ini_get(&ini, "interval_min", NULL)) && v[0])
        c->interval_min = atoi(v);
    if ((v = ini_get(&ini, "auto_apply", NULL)) && v[0])
        c->auto_apply = atoi(v) ? 1 : 0;
    if ((v = ini_get(&ini, "zip_password", NULL)) && v[0])
        snprintf(c->zip_password, sizeof(c->zip_password), "%s", v);
    if ((v = ini_get(&ini, "backup_server_url", NULL)) && v[0])
        snprintf(c->backup_url, sizeof(c->backup_url), "%s", v);

    /* ---- 分离式升级服务器（厂商 OTA 常在一台独立的机器/端口上）---- */
    if ((v = ini_get(&ini, "fota_enable", NULL)))
        c->enabled = atoi(v) ? 1 : 0;
    if ((v = ini_get(&ini, "UP_SERVER_NAME", NULL)) && v[0])
        snprintf(c->up_server_name, sizeof(c->up_server_name), "%s", v);
    if ((v = ini_get(&ini, "HOST_FIELD", NULL)) && v[0])
        snprintf(c->host_field, sizeof(c->host_field), "%s", v);
    if ((v = ini_get(&ini, "UP_SERVER_PORT", NULL)) && v[0]) {
        int p = atoi(v);
        if (p > 0 && p < 65536) c->up_server_port = p;
    }
    if ((v = ini_get(&ini, "URI_FIELD", NULL)) && v[0])
        snprintf(c->uri_field, sizeof(c->uri_field), "%s", v);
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

/* ------------------------------------------------------------ 服务器地址 */
/* idx: 0 = 主，1 = 备用。两种模式：
 *   ① server_url / backup_server_url 有值 -> 直接用
 *   ② 否则用 HOST_FIELD / UP_SERVER_PORT / URI_FIELD 拼
 * 返回 0 成功，-1 = 这个槽位没配置。 */
int ota_base_url(ota_ctx_t *c, int idx, char *out, size_t cap)
{
    const char *simple = idx ? c->backup_url : c->server_url;
    size_t n;

    out[0] = 0;
    if (simple && simple[0]) {
        /* 允许只写 host/path，协议由 SCHEME 决定 */
        if (strstr(simple, "://"))
            snprintf(out, cap, "%s", simple);
        else
            snprintf(out, cap, "%s://%s", c->scheme[0] ? c->scheme : "http", simple);
    } else if (idx == 0 && c->host_field[0]) {
        /* 分离式：只对主槽位生效（备用要么给完整地址，要么没有） */
        const char *sc = c->scheme[0] ? c->scheme : "http";
        int defport = strcmp(sc, "https") ? 80 : 443;
        if (c->up_server_port == defport)
            snprintf(out, cap, "%s://%s%s", sc, c->host_field, c->uri_field);
        else
            snprintf(out, cap, "%s://%s:%d%s",
                     sc, c->host_field, c->up_server_port, c->uri_field);
    } else {
        return -1;
    }
    /* 去掉结尾的 /，拼路径时省事 */
    n = strlen(out);
    while (n > 0 && out[n - 1] == '/') out[--n] = 0;
    return 0;
}

/* ------------------------------------------------------------ 版本 */
/* 只比第一段数字：v82 / v83 / 2024.1 这类都能用 */
/* 版本核心号：取字符串里**最后一个** V<数字>（没有就退回最后一段数字）。
   为什么要这样：我们的版本串是 SZ50-V510-AX1200-V92，
   老实现取"第一个数字"会从 SZ50 里取到 50，跟远端 v3 比就永远判错。 */
static int ver_core(const char *s)
{
    const char *p = s, *last = NULL, *q;

    while (p && *p) {
        q = strchr(p, 'V');
        if (!q) q = strchr(p, 'v');
        if (!q) break;
        if (isdigit((unsigned char)q[1])) {
            last = q + 1;
            p = q + 1;
        } else {
            p = q + 1;
        }
    }
    if (last) return atoi(last);
    /* 兜底：最后一段连续数字 */
    {
        const char *r = s, *best = NULL;
        while (*r) {
            if (isdigit((unsigned char)*r)) {
                best = r;
                while (isdigit((unsigned char)*r)) r++;
            } else r++;
        }
        return best ? atoi(best) : 0;
    }
}

int ota_version_gt(const char *a, const char *b)
{
    return ver_core(a) > ver_core(b);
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

/* ★★ 2026-12-13：msg 里会带脏字节（实测状态文件出现 "msg=P\xbb\xbf..."，
   被网页读成乱码）。来源是各条出错路径里那些没初始化的 err 缓冲 / 从
   unzip.err、curl 的 stderr 里原样搬来的二进制。与其逐条堵，不如在**出口**
   统一净化：剔掉控制字符、丢掉不成形的 UTF-8 序列，保证 ota.status 一定是
   干净的纯文本。 */
static void sanitize_text(char *s)
{
    unsigned char *p = (unsigned char *)s;
    char *w = s;

    while (*p) {
        unsigned char c = *p;
        if (c < 0x20 || c == 0x7f) { p++; continue; }          /* 控制字符 */
        if (c < 0x80) { *w++ = (char)*p++; continue; }

        {   /* 多字节：整段校验，不合法就丢掉这个首字节继续往后找 */
            int len = ((c & 0xE0) == 0xC0) ? 2
                    : ((c & 0xF0) == 0xE0) ? 3
                    : ((c & 0xF8) == 0xF0) ? 4 : 0;
            int k, ok = (len > 0);
            for (k = 1; ok && k < len; k++)
                if ((p[k] & 0xC0) != 0x80) ok = 0;
            if (!ok) { p++; continue; }
            for (k = 0; k < len; k++) *w++ = (char)*p++;
        }
    }
    *w = 0;
}

void ota_write_status(ota_ctx_t *c, const char *state, const char *ver, const char *msg)
{
    char p[600], buf[600], m[384], v[96];

    snprintf(m, sizeof(m), "%s", msg ? msg : "");
    sanitize_text(m);
    snprintf(v, sizeof(v), "%s", ver ? ver : "");
    sanitize_text(v);

    paths(c, "ota.status", p, sizeof(p));
    snprintf(buf, sizeof(buf),
             "state=%s\nver=%s\nts=%ld\nmsg=%s\n",
             state, v, (long)time(NULL), m);
    write_file_atomic(p, buf, (long)strlen(buf));
}

/* ------------------------------------------------------------ 检查更新 */
/* 远端约定：<server_url>/latest.json
 *   {"ver":"v1","file":"demo-ota-v1.zip","sha256":"…","size":1234} */
/* 对单个服务器做一次检查。0=有新版本 1=已最新 3=网络错 4=数据不对 */
static int check_one(ota_ctx_t *c, const char *base,
                     char *new_ver, int vercap, char *file, int filecap)
{
    char url[1024], idx[700], local[64];
    char fv[64], fs[256];        /* ★ 必须先拷出来：json_free 之后原指针就悬空了 */
    char meta_date[32] = "";
    char meta_notes[2048] = "";
    long meta_size = 0;
    char *txt;
    jval *root;
    int via_sel = 0;             /* 本轮是否选中了 via（中间版本） */

    /* ★ 2026-12-13：GitHub raw 走 CDN，latest.json 有 ~5 分钟缓存。
       缓存期内刚发布的版本看不到（设备"检测不到更新"或"点了安装却没反应"）。
       GitHub 会忽略未知查询参数、但 CDN 按完整 URL 缓存 —— 加个时间戳就等于绕过缓存。 */
    snprintf(url, sizeof(url), "%s/latest.json?t=%ld", base, (long)time(NULL));
    snprintf(idx, sizeof(idx), "%s/latest.json", c->work_dir);
    LOG("检查 %s", url);

    txt = net_get_text(url, c->token, c->up_server_name);
    if (!txt) {
        char e[200];
        net_last_error(e, sizeof(e));
        ERR("取 latest.json 失败：%s", e[0] ? e : "无响应");
        /* ★ 2026-12-13：主站超时一次就切备用，而备用(jsDelivr @main)缓存很旧，
           于是"刚发布的版本检测不到"。这里先重试一次主站（换时间戳），还不行才返回。 */
        LOG("重试主服务器…");
        snprintf(url, sizeof(url), "%s/latest.json?t=%ld", base, (long)time(NULL) + 1);
        txt = net_get_text(url, c->token, c->up_server_name);
        if (!txt) {
            net_last_error(e, sizeof(e));
            ERR("重试仍失败：%s", e[0] ? e : "无响应");
            return 3;
        }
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
    g_remote_size = (long)json_num(root, "size", 0);
    /* ★★★ 2026-12-06：**按型号取包（models 映射）**。
       latest.json 可以是：
         { "ver":"V93", "file":"...any.zip",        // 顶层：给老 fota 的兜底/引导包
           "models": {
             "ac886":  { "ver":"V93","file":"...ac886.zip","sha256":..,"size":.. },
             "ax1200": { "ver":"V93","file":"...ax1200.zip", ... } } }
       设备配了 model= 时优先用 models[model]，**下载前就选对包**，
       不再出现"AX1200 下 13MB 的 AC886 包再被拒"。
       老 fota 不认 models，只会走顶层 any 包 —— 装上后新 fota 再取专属包。 */
    if (c->model[0]) {
        jval *ms = json_get(root, "models");
        if (ms && ms->t == J_OBJ) {
            jval *me = json_get(ms, c->model);
            if (me && me->t == J_OBJ) {
                const char *mv = json_str(me, "ver", "");
                const char *mf = json_str(me, "file", "");
                if (mv[0] && mf[0]) {
                    snprintf(fv, sizeof(fv), "%s", mv);
                    snprintf(fs, sizeof(fs), "%s", mf);
                    LOG("按型号取包：%s -> %s", c->model, mf);
                    /* 型号条目自己的说明优先 */
                    {
                        const char *md = json_str(me, "date", "");
                        const char *mn = json_str(me, "notes", "");
                        double msz = json_num(me, "size", 0);
                        if (md[0]) snprintf(meta_date, sizeof(meta_date), "%s", md);
                        if (mn[0]) snprintf(meta_notes, sizeof(meta_notes), "%s", mn);
                        if (msz > 0) { meta_size = (long)msz; g_remote_size = meta_size; }
                    }
                }
            }
        }
    }

    /* ★★★ 2026-12-06：**分级升级（via 链）**。
       latest.json 可以带 "via": {ver,file,...}，表示"必须先装这一版"。
       例：设备在 V88，远端最新 V93，但 V93 要求先过 V91 ——
       这里就会把目标改写成 V91；装完 V91 后下一轮检测自然拿到 V93。
       允许嵌套 via（V93 -> V91 -> V88），从外往里走，取**最后一个仍高于本地**的。
       注意：必须用本地版本号判断，所以先读 local。 */
    {
        char local0[64];
        jval *vobj;
        int hop = 0;
        jval *sel = NULL;

        ota_ver_read(c, local0, sizeof(local0));
        vobj = json_get(root, "via");
        while (vobj && vobj->t == J_OBJ && hop < 5) {
            const char *vv = json_str(vobj, "ver", "");
            const char *vf = json_str(vobj, "file", "");
            if (!vv[0] || !vf[0]) break;
            if (ver_core(vv) > ver_core(local0)) {
                snprintf(fv, sizeof(fv), "%s", vv);
                snprintf(fs, sizeof(fs), "%s", vf);
                sel = vobj;
                hop++;
            }
            vobj = json_get(vobj, "via");
        }
        if (sel) {
            via_sel = 1;
            LOG("分级升级：本地 %s，先装中间版本 %s", local0, fv);
            /* 中间版本自己的说明优先 */
            {
                char rp2[600], buf[4096];
                const char *vd = json_str(sel, "date", "");
                const char *vn = json_str(sel, "notes", "");
                double vsz = json_num(sel, "size", 0);
                if (vd && vd[0]) {
                    paths(c, "ota.remote.date", rp2, sizeof(rp2));
                    snprintf(buf, sizeof(buf), "%s\n", vd);
                    write_file_atomic(rp2, buf, (long)strlen(buf));
                }
                if (vn && vn[0]) {
                    paths(c, "ota.remote.notes", rp2, sizeof(rp2));
                    write_file_atomic(rp2, vn, (long)strlen(vn));
                }
                if (vsz > 0) {
                    g_remote_size = (long)vsz;
                    paths(c, "ota.remote.size", rp2, sizeof(rp2));
                    snprintf(buf, sizeof(buf), "%ld\n", (long)vsz);
                    write_file_atomic(rp2, buf, (long)strlen(buf));
                }
            }
        }
    }

    /* ★ 2026-12-06：版本号/发布日期/更新说明/体积都从 latest.json 里取，
       落到 work_dir 下的小文件 —— 这样"看版本和更新内容"根本不用拉整包。 */
    {
        char rp2[600], buf[4096];
        const char *d = json_str(root, "date", "");
        const char *n = json_str(root, "notes", "");
        double sz = json_num(root, "size", 0);
        /* 本轮选了 via 就以 via 的说明为准；否则每轮都用主条目刷新，
           避免上一轮的中间版本说明残留（踩过：测试后 remote_date 一直是旧值） */
        {
            if (!via_sel) {
                paths(c, "ota.remote.date", rp2, sizeof(rp2));
                snprintf(buf, sizeof(buf), "%s\n", meta_date[0] ? meta_date : (d ? d : ""));
                write_file_atomic(rp2, buf, (long)strlen(buf));
                paths(c, "ota.remote.notes", rp2, sizeof(rp2));
                if (meta_notes[0]) write_file_atomic(rp2, meta_notes, (long)strlen(meta_notes));
                else write_file_atomic(rp2, n ? n : "", (long)strlen(n ? n : ""));
                paths(c, "ota.remote.size", rp2, sizeof(rp2));
                snprintf(buf, sizeof(buf), "%ld\n", meta_size > 0 ? meta_size : (long)sz);
                write_file_atomic(rp2, buf, (long)strlen(buf));
            }
        }
    }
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

    /* 记下"最新版本"，网页那行要显示它（不管有没有更新都记） */
    {
        char rp[600], buf[96];
        paths(c, "ota.remote", rp, sizeof(rp));
        snprintf(buf, sizeof(buf), "%s\n", fv);
        write_file_atomic(rp, buf, (long)strlen(buf));
    }

    ota_ver_read(c, local, sizeof(local));
    LOG("远端 %s / 本地 %s", fv, local);
    if (!strcmp(local, "unknown") || ota_version_gt(fv, local)) {
        LOG("发现新版本");
        return 0;
    }
    LOG("已是最新");
    return 1;
}

/* 依次尝试主服务器、备用服务器。base 回传命中的那个，
 * 保证随后下载走的是同一台 —— 否则主备内容不一致时会拿到错的包。 */
int ota_check(ota_ctx_t *c, char *new_ver, int vercap, char *file, int filecap,
              char *base, int basecap)
{
    int i, rc = 3, tried = 0;

    if (new_ver) new_ver[0] = 0;
    if (file) file[0] = 0;
    if (base) base[0] = 0;

    if (!c->enabled) {
        ERR("fota_enable=0，自动升级已关闭");
        return 2;
    }

    for (i = 0; i < 2; i++) {
        char b[512];
        if (ota_base_url(c, i, b, sizeof(b)) != 0) continue;
        tried++;
        rc = check_one(c, b, new_ver, vercap, file, filecap);
        if (rc == 0 || rc == 1) {
            if (base) snprintf(base, basecap, "%s", b);
            /* ★ 检查结果写回状态：否则"上次发现新版本"会一直挂着，
               实际已经是最新了，网页却还显示"检测到新版本" */
            if (rc == 0) {
                ota_write_status(c, "update_available", new_ver, "found");
            } else {
                char lv[64];
                ota_ver_read(c, lv, sizeof(lv));
                ota_write_status(c, "up_to_date", lv, "latest");
            }
            return rc;
        }
        if (i == 0) {
            char b1[512];
            if (ota_base_url(c, 1, b1, sizeof(b1)) == 0)
                LOG("主服务器失败，改用备用服务器");
        }
    }
    if (!tried)
        ERR("没有可用的升级服务器：配 server_url，或配 HOST_FIELD/UP_SERVER_PORT/URI_FIELD");
    return rc;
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
/* 解压密码：包被 AES 包了一层（不是 zip）时用它解开。
 * ★ 必须显式 -md sha256：openssl 1.0 默认 md5、1.1+ 默认 sha256，
 *   不写死摘要两边就解不开（实测设备是 1.0.2p，本机是 3.x）。
 * 生成方式见 README / tools/make_package.py --password。 */
static int unwrap_package(ota_ctx_t *c, const char *in, char *out, size_t cap,
                          char *err, int errcap)
{
    char cmd[1800], m[3] = { 0 };
    FILE *f;
    int rc;

    if (!c->zip_password[0]) {
        snprintf(err, errcap, "包不是 zip，且没有配置 zip_password");
        return -1;
    }
    snprintf(out, cap, "%s/unwrapped.zip", c->work_dir);
    snprintf(cmd, sizeof(cmd),
             "openssl enc -d -aes-256-cbc -md sha256 -pass pass:'%s' -in '%s' -out '%s' 2>&1",
             c->zip_password, in, out);

    LOG("包已加密，用 zip_password 解开…");
    rc = system(cmd);
    if (rc != 0) {
        snprintf(err, errcap, "解密失败（密码错误或包损坏）");
        unlink(out);
        return -1;
    }
    f = fopen(out, "rb");
    if (!f || fread(m, 1, 2, f) != 2) {
        if (f) fclose(f);
        snprintf(err, errcap, "解密后不是 zip");
        unlink(out);
        return -1;
    }
    fclose(f);
    if (strcmp(m, "PK")) {
        snprintf(err, errcap, "解密后不是 zip");
        unlink(out);
        return -1;
    }
    return 0;
}

int ota_apply(ota_ctx_t *c, const char *zip, int dry)
{
    char stage[700], cmd[1400], err[256] = "";
    char unwrapped[900], pkg[900];
    struct stat st;
    char magic[3] = { 0 };

    if (!zip || !zip[0]) { ERR("没指定 zip"); return 1; }
    if (stat(zip, &st) != 0) { ERR("找不到包：%s", zip); ota_write_status(c, "fail", "", "zip not found"); return 1; }
    {
        FILE *f = fopen(zip, "rb");
        if (!f || fread(magic, 1, 2, f) != 2) { if (f) fclose(f); ERR("读不了包"); return 1; }
        fclose(f);
    }

    snprintf(pkg, sizeof(pkg), "%s", zip);
    if (strcmp(magic, "PK")) {
        /* 不是 zip —— 可能是加密容器 */
        if (unwrap_package(c, zip, unwrapped, sizeof(unwrapped), err, sizeof(err)) != 0) {
            ERR("%s：%s", zip, err);
            ota_write_status(c, "fail", "", err);
            return 1;
        }
        snprintf(pkg, sizeof(pkg), "%s", unwrapped);
    }

    snprintf(stage, sizeof(stage), "%s/stage", c->work_dir);
    mkdir_p(c->work_dir);
    LOG("解压到 %s", stage);
    /* ★ 2026-12-06：解压在这颗 CPU 上要 20~30 秒，这段时间网页只看到
       "installing + 上一步的 100%"，很困惑。单独报一个 extract 阶段。 */
    progress_write(c, "extract", 0, 0);
    snprintf(cmd, sizeof(cmd),
             "rm -rf '%s' && mkdir -p '%s' && unzip -o -q '%s' -d '%s' 2>%s/unzip.err",
             stage, stage, pkg, stage, c->work_dir);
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

    /* ★ 2026-12-06：**别用 manifest 的 ver 覆盖包自带的 ota.ver**。
       包里（routes/<机型>/data/.../ota.ver）带的是带型号的完整标签
       （SZ50-V510-AC886-V92），而 manifest 只有 V92。
       以前无条件 ver_write 会把标签冲成 "V92"，概览页就少了型号。
       规则：包里的版本核心号与 manifest 一致就保留包里的；否则才写 manifest 的。 */
    {
        char cur[64];
        ota_ver_read(c, cur, sizeof(cur));
        if (!cur[0] || !strcmp(cur, "unknown") || ver_core(cur) != ver_core(g_ver)) {
            ver_write(c, g_ver);
        } else {
            LOG("保留包内版本标签：%s", cur);
        }
    }
    ota_write_status(c, "ok", g_ver, "installed");
    LOG("安装完成：%s", g_ver);

    if (g_reboot) {
        LOG("按包要求重启…");
        sync();
        (void)!system("( sleep 2; reboot ) &");
    }
    return 0;
}

/* ------------------------------------------------------------ 进度
 * ★ 2026-12-06：网页要显示"下载 xx% / 安装 n/N"，所以进度单独落一个文件，
 *   由 -status 读出来（phase/done/total）。下载阶段没法从 curl 里拿回调，
 *   就用 fork + 轮询目标文件大小；安装阶段由 start-ota.sh 自己写。 */
static void progress_write(ota_ctx_t *c, const char *phase, long done, long total)
{
    char p[700];
    FILE *f;
    /* ★ 进度文件必须放 work_dir：start-ota.sh 也写这里（$WORK/ota.progress）。
       paths() 走的是配置目录，两边会对不上 —— 踩过一次，安装阶段的进度永远不显示。 */
    snprintf(p, sizeof(p), "%s/ota.progress", c->work_dir);
    f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "phase=%s\ndone=%ld\ntotal=%ld\nts=%ld\n",
            phase, done, total, (long)time(NULL));
    fclose(f);
}

static int download_with_progress(ota_ctx_t *c, const char *url, const char *out,
                                  long total, char *err, int errcap)
{
    pid_t pid;
    int st = 0, rc = -1;
    struct stat sb;

    progress_write(c, "download", 0, total);
    pid = fork();
    if (pid == 0) {
        /* 子进程：阻塞下载（net_download 内部是 system(curl)） */
        _exit(net_download(url, c->token, c->up_server_name, out, NULL,
                           err, errcap) == 0 ? 0 : 1);
    }
    if (pid < 0) {
        /* fork 不了就退回同步下载（没有进度，但功能不丢） */
        rc = net_download(url, c->token, c->up_server_name, out, NULL, err, errcap);
        progress_write(c, "download", total, total);
        return rc;
    }
    for (;;) {
        pid_t w = waitpid(pid, &st, WNOHANG);
        long done = 0;
        if (stat(out, &sb) == 0 && sb.st_size > 0) done = (long)sb.st_size;
        progress_write(c, "download", done, total);
        if (w == pid) {
            rc = (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : -1;
            break;
        }
        if (w < 0) break;
        usleep(300 * 1000);
    }
    if (rc == 0) progress_write(c, "download", total, total);
    return rc;
}

int ota_update(ota_ctx_t *c)
{
    char ver[64], file[256], base[512], url[1200], zip[900], err[256];
    char cand[2][512];
    int nc = 0, i, t, ok = 0;
    int rc = ota_check(c, ver, sizeof(ver), file, sizeof(file), base, sizeof(base));

    if (rc != 0) return rc;              /* 1=已最新 2/3/4=错误 */
    snprintf(zip, sizeof(zip), "%s/%s", c->work_dir, file);

    /* ★★ 2026-12-13：下载要能自己换源重试。
       检查只取一个几 KB 的 latest.json（已经带"主站失败先重试一次再切备用"），
       而下载的是整包，更容易被掐 —— 实测连接不断、数据也不动，
       用户看到的就是"正在下载 3%"卡十几分钟然后失败。
       顺序：检查命中的源两次 → 另一个源两次。net_download 里加了
       "连续 40 秒低于 2KB/s 就放弃"，所以单次失败不会拖太久。 */
    snprintf(cand[nc++], sizeof(cand[0]), "%s", base);
    for (i = 0; i < 2 && nc < 2; i++) {
        char alt[512];
        if (ota_base_url(c, i, alt, sizeof(alt)) != 0) continue;
        if (!strcmp(alt, base)) continue;
        snprintf(cand[nc++], sizeof(cand[0]), "%s", alt);
    }

    ota_write_status(c, "downloading", ver, "start");
    for (i = 0; i < nc && !ok; i++) {
        for (t = 0; t < 2 && !ok; t++) {
            snprintf(url, sizeof(url), "%s/%s", cand[i], file);
            LOG("下载 %s（第 %d 次）", url, t + 1);
            if (download_with_progress(c, url, zip, g_remote_size, err, sizeof(err)) == 0) {
                ok = 1;
            } else {
                ERR("下载失败：%s", err);
                unlink(zip);
            }
        }
        if (!ok && i + 1 < nc) LOG("换另一个源再试…");
    }

    if (!ok) {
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
    {
        char b0[512], b1[512];
        if (ota_base_url(c, 0, b0, sizeof(b0)) == 0) printf("server=%s\n", b0);
        else printf("server=\n");
        if (ota_base_url(c, 1, b1, sizeof(b1)) == 0) printf("backup=%s\n", b1);
    }
    printf("enabled=%d\n", c->enabled);
    printf("interval_min=%d\n", c->interval_min);
    printf("auto_apply=%d\n", c->auto_apply);
    printf("model=%s\n", c->model[0] ? c->model : "");
    ota_ver_read(c, local, sizeof(local));
    printf("local_ver=%s\n", local);
    {
        char rp[600], *rb;
        paths(c, "ota.remote", rp, sizeof(rp));
        rb = slurp(rp, NULL);
        if (rb) {
            rb[strcspn(rb, "\r\n")] = 0;
            printf("remote_ver=%s\n", rb);
            free(rb);
        } else {
            printf("remote_ver=\n");
        }
    }
    {
        char rp[600], *b;
        paths(c, "ota.remote.date", rp, sizeof(rp));
        b = slurp(rp, NULL);
        if (b) { b[strcspn(b, "\r\n")] = 0; printf("remote_date=%s\n", b); free(b); }
        else puts("remote_date=");

        paths(c, "ota.remote.size", rp, sizeof(rp));
        b = slurp(rp, NULL);
        if (b) { b[strcspn(b, "\r\n")] = 0; printf("remote_size=%s\n", b); free(b); }
        else puts("remote_size=0");

        paths(c, "ota.remote.notes", rp, sizeof(rp));
        b = slurp(rp, NULL);
        printf("remote_notes=");
        if (b) {
            /* 多行 -> 单行，换行变字面量 \\n，前端 split 回来 */
            char *q = b;
            while (*q) {
                if (*q == '\n') fputs("\\n", stdout);
                /* ★ 必须转 unsigned char：ARM 上 char 有符号，
                   中文 UTF-8 字节(>=0x80) 会变负数，fputc 出来就是乱码 */
                else if (*q != '\r') fputc((unsigned char)*q, stdout);
                q++;
            }
            free(b);
        }
        puts("");
    }
    {
        char pp[700], *b2;
        snprintf(pp, sizeof(pp), "%s/ota.progress", c->work_dir);
        b2 = slurp(pp, NULL);
        if (b2) {
            char *ln2 = b2;
            while (ln2 && *ln2) {
                char *nl3 = strchr(ln2, '\n');
                if (nl3) *nl3 = 0;
                if (ln2[0]) puts(ln2);
                if (!nl3) break;
                ln2 = nl3 + 1;
            }
            free(b2);
        }
    }
    if (statvfs(c->work_dir, &vfs) == 0)
        printf("free_work_kb=%ld\n", (long)(vfs.f_bavail * vfs.f_frsize / 1024));
    else
        puts("free_work_kb=0");
}

/* ------------------------------------------------------------ 定时检测 */
static void lastcheck_path(ota_ctx_t *c, char *out, size_t cap)
{
    paths(c, "ota.lastcheck", out, cap);
}

int ota_due(ota_ctx_t *c)
{
    char p[600], *b;
    time_t last = 0, now = time(NULL);

    if (!c->enabled || c->interval_min <= 0) return 0;
    lastcheck_path(c, p, sizeof(p));
    b = slurp(p, NULL);
    if (b) { last = (time_t)atol(b); free(b); }
    if (last <= 0) return 1;
    if (now < last) return 1;              /* 时钟被改小了，别卡死 */
    return (now - last) >= (time_t)c->interval_min * 60;
}

void ota_mark_checked(ota_ctx_t *c)
{
    char p[600], buf[64];
    lastcheck_path(c, p, sizeof(p));
    snprintf(buf, sizeof(buf), "%ld\n", (long)time(NULL));
    write_file_atomic(p, buf, (long)strlen(buf));
}
