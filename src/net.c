#define _GNU_SOURCE
#include "net.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#ifndef OTA_TMPDIR
#define OTA_TMPDIR "/tmp"
#endif

#define ERRFILE OTA_TMPDIR "/ota_curl.err"

static void build_cmd(char *cmd, size_t cap, const char *url, const char *token,
                      const char *outfile, int quiet)
{
    char hdr[400] = "";

    if (token && token[0]) {
        snprintf(hdr, sizeof(hdr),
                 "-H 'Authorization: Bearer %s' "
                 "-H 'Accept: application/vnd.github.raw+json' ", token);
    }

    if (outfile) {
        snprintf(cmd, cap,
                 "curl -fsSL -m 600 %s -A embedded-ota/1.0 -o '%s' '%s' 2>" ERRFILE,
                 hdr, outfile, url);
    } else {
        snprintf(cmd, cap,
                 "curl -fsS%s -m 30 %s -A embedded-ota/1.0 '%s' 2>" ERRFILE " >" OTA_TMPDIR "/ota_get.txt",
                 quiet ? "" : "S", hdr, url);
    }
}

void net_last_error(char *out, int cap)
{
    char *b = slurp(ERRFILE, NULL);

    out[0] = 0;
    if (b) {
        snprintf(out, cap, "%s", b);
        free(b);
    }
    out[strcspn(out, "\r\n")] = 0;
}

char *net_get_text(const char *url, const char *token)
{
    char cmd[2048];
    char *txt;

    build_cmd(cmd, sizeof(cmd), url, token, NULL, 0);
    if (system(cmd) != 0) return NULL;
    txt = slurp(OTA_TMPDIR "/ota_get.txt", NULL);
    return txt;
}

int net_download(const char *url, const char *token, const char *outfile,
                 const char *sha256, char *err, int errcap)
{
    char cmd[2048];
    struct stat st;
    char hex[65];

    build_cmd(cmd, sizeof(cmd), url, token, outfile, 0);
    if (system(cmd) != 0) {
        net_last_error(err, errcap);
        if (!err[0]) snprintf(err, errcap, "curl 失败");
        return -1;
    }
    if (stat(outfile, &st) != 0 || st.st_size <= 0) {
        snprintf(err, errcap, "下载的文件为空");
        return -1;
    }
    if (sha256 && sha256[0]) {
        if (sha256_file(outfile, hex) != 0 || strcmp(hex, sha256)) {
            snprintf(err, errcap, "下载内容 sha256 不符");
            unlink(outfile);
            return -1;
        }
    }
    return 0;
}
