/* ota.h -- OTA 业务：检查更新 / 下载 / 校验 / 交给包的 start-ota.sh */
#ifndef OTA_OTA_H
#define OTA_OTA_H

#include <stddef.h>

#define OTA_VER_STR "1.0.0"

/* 默认配置文件；设备侧可以在编译时 -DOTA_CONF_PATH=\"/mnt/data/.../ota.ini\" 覆盖 */
#ifndef OTA_CONF_PATH
#define OTA_CONF_PATH "/etc/ota.ini"
#endif

typedef struct {
    char conf_path[512];    /* .ini 文件路径 */
    char dir[512];          /* .ini 所在目录（含结尾 /），状态文件也放这儿 */
    char work_dir[512];     /* 临时目录（必须可写，建议 tmpfs） */

    int  enabled;           /* fota_enable：0 = 关掉自动升级（-c/-d 直接拒绝） */

    /* 服务器地址：两种写法
     *   ① 简单模式：server_url 直接给完整根地址
     *   ② 分离式：server_url 为空时，用下面四个字段拼
     *        http://HOST_FIELD[:UP_SERVER_PORT]URI_FIELD
     *      UP_SERVER_NAME 非空时作为 HTTP Host 头（虚拟主机/按域名分流） */
    char scheme[8];         /* http / https，分离式拼地址用，也用于补全 server_url */
    char server_url[512];
    char backup_url[512];   /* 备用服务器，主服务器失败时自动重试 */
    char up_server_name[128];
    char host_field[128];
    int  up_server_port;
    char uri_field[256];

    char zip_password[128]; /* 升级包解压密码（AES 容器，见 README） */
    char asset_prefix[128]; /* 文件名前缀，可选 */
    char token[256];        /* 私有源才需要 */
    char model[64];         /* 机型/设备标识；为空则不校验 */

    /* 自动检测 */
    int  interval_min;      /* 检测间隔（分钟），0 = 关闭定时检测 */
    int  auto_apply;        /* 1 = 发现新版本自动装；0 = 只报告 */
} ota_ctx_t;

/* 载入配置：path 为 NULL 时用编译期默认 CONF_PATH */
void ota_ctx_init(ota_ctx_t *c, const char *path);

/* 从配置里重新读取（-set 之后需要刷新） */
void ota_ctx_reload(ota_ctx_t *c);

/* 检查更新。返回：0=有新版本 1=已最新 2=未配置服务器 3=网络错 4=未找到包 */
int ota_check(ota_ctx_t *c, char *new_ver, int vercap, char *file, int filecap,
              char *base, int basecap);

/* 组装第 idx 个服务器根地址（0=主 1=备）；返回 0 成功，-1 = 没配置 */
int ota_base_url(ota_ctx_t *c, int idx, char *out, size_t cap);

/* 下载并安装。返回 0 成功，其它为错误码 */
int ota_update(ota_ctx_t *c);

/* 校验（dry=1 只校验不改文件）并安装一个本地 zip */
int ota_apply(ota_ctx_t *c, const char *zip, int dry);

/* 用上次安装前的备份回滚 */
int ota_rollback(ota_ctx_t *c);

/* 打印状态（KEY=VALUE） */
void ota_status(ota_ctx_t *c);

/* 定时检测是否到点（守护里每轮调用）；返回 1 = 该检查了 */
int ota_due(ota_ctx_t *c);

/* 记录一次检测完成 */
void ota_mark_checked(ota_ctx_t *c);

/* 状态文件读写（供外部 UI 轮询） */
void ota_write_status(ota_ctx_t *c, const char *state, const char *ver, const char *msg);
void ota_ver_read(ota_ctx_t *c, char *out, int cap);

/* 版本比较：a 比 b 新返回 1 */
int ota_version_gt(const char *a, const char *b);

#endif
