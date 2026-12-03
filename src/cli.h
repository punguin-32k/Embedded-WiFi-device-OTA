/* cli.h -- 命令行解析 */
#ifndef OTA_CLI_H
#define OTA_CLI_H

typedef enum {
    CMD_DAEMON = 0,
    CMD_HELP,
    CMD_VERSION,
    CMD_CHECK,
    CMD_DOWNLOAD,
    CMD_STATUS,
    CMD_APPLY,
    CMD_VERIFY,
    CMD_ROLLBACK,
    CMD_SET,
    CMD_GET
} cmd_t;

typedef struct {
    cmd_t cmd;
    const char *arg1;      /* apply/verify 的 zip；set/get 的 key */
    const char *arg2;      /* set 的 value */
    const char *conf;      /* -conf 指定的 ini */
} cli_t;

/* 解析命令行；返回 0 成功，非 0 = 参数错误（已打印提示） */
int cli_parse(int argc, char **argv, cli_t *out);

void cli_usage(void);

#endif
