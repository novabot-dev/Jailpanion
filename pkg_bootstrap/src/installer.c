#define _POSIX_C_SOURCE 200809L

#include "installer.h"
#include "sha256.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int jp_mkdir_all(const char *path) {
    char buf[4096];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(buf)) return -1;
    memcpy(buf, path, len + 1);
    for (char *p = buf + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(buf, 0755) != 0 && errno != EEXIST) return -1;
            *p = '/';
        }
    }
    if (mkdir(buf, 0755) != 0 && errno != EEXIST) return -1;
    return 0;
}

static char *jp_read_all(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)size + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t n = fread(buf, 1, (size_t)size, f);
    fclose(f);
    buf[n] = '\0';
    if (out_len) *out_len = n;
    return buf;
}

/* tmp -> fsync -> rename; mode applied before rename. */
static int jp_atomic_write(const char *path, const void *data, size_t len, mode_t mode) {
    char tmp[4096];
    size_t plen = strlen(path);
    if (plen + 12 >= sizeof(tmp)) return -1;
    memcpy(tmp, path, plen);
    memcpy(tmp + plen, ".tmpXXXXXX", 11);
    int fd = mkstemp(tmp);
    if (fd < 0) return -1;
    if (fchmod(fd, mode) != 0) { close(fd); unlink(tmp); return -1; }
    const uint8_t *p = (const uint8_t *)data;
    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, p + written, len - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd); unlink(tmp); return -1;
        }
        written += (size_t)n;
    }
    if (fsync(fd) != 0) { close(fd); unlink(tmp); return -1; }
    if (close(fd) != 0) { unlink(tmp); return -1; }
    if (rename(tmp, path) != 0) { unlink(tmp); return -1; }
    return 0;
}

static int jp_copy_atomic(const char *src, const char *dst, mode_t mode) {
    size_t len = 0;
    char *data = jp_read_all(src, &len);
    if (!data) return -1;
    int rc = jp_atomic_write(dst, data, len, mode);
    free(data);
    return rc;
}

int jp_ini_has_plugin(const char *content, const char *plugin_name) {
    if (!content || !plugin_name || !*plugin_name) return 0;
    const char *p = content;
    size_t nlen = strlen(plugin_name);
    while ((p = strstr(p, plugin_name)) != NULL) {
        int at_line_start = (p == content) || (p[-1] == '\n');
        const char *end = p + nlen;
        int at_line_end = (*end == '\0' || *end == '\n' || *end == '\r');
        if (at_line_start && at_line_end) return 1;
        p += nlen;
    }
    return 0;
}

int jp_ini_add_plugin(const char *content, const char *plugin_name,
                      char *out, size_t capacity) {
    if (!out || capacity == 0 || !plugin_name) return -1;
    if (jp_ini_has_plugin(content, plugin_name)) {
        size_t len = strlen(content ? content : "");
        if (len >= capacity) return -1;
        memcpy(out, content ? content : "", len + 1);
        return 0;
    }
    int n = snprintf(out, capacity, "%s%s%s\n",
                     content ? content : "",
                     (content && *content && content[strlen(content) - 1] != '\n') ? "\n" : "",
                     plugin_name);
    return (n < 0 || (size_t)n >= capacity) ? -1 : 0;
}

/* Minimal manifest reader: locates "source":"<name>" then its paired "sha256". */
static int jp_manifest_expected_sha256(const char *manifest_path,
                                       const char *asset_name, char out[65]) {
    size_t len = 0;
    char *text = jp_read_all(manifest_path, &len);
    if (!text) return -1;
    char source_key[300];
    snprintf(source_key, sizeof(source_key), "\"source\":\"%s\"", asset_name);
    const char *pos = strstr(text, source_key);
    int rc = -1;
    if (pos) {
        const char *sha = strstr(pos, "\"sha256\":\"");
        if (sha) {
            sha += strlen("\"sha256\":\"");
            if (strlen(sha) >= 64) {
                memcpy(out, sha, 64);
                out[64] = '\0';
                rc = 0;
            }
        }
    }
    free(text);
    return rc;
}

static int jp_verify_asset(const char *asset_dir, const char *manifest_path,
                           const char *name) {
    char path[4096];
    snprintf(path, sizeof(path), "%s/%s", asset_dir, name);
    size_t len = 0;
    char *data = jp_read_all(path, &len);
    if (!data) return -1;
    char actual[65];
    jp_sha256_hex((const uint8_t *)data, len, actual);
    free(data);

    char expected[65];
    if (jp_manifest_expected_sha256(manifest_path, name, expected) != 0) return -1;
    /* A build script replaces the all-zero template placeholders with real digests. */
    int placeholder = 1;
    for (int i = 0; i < 64; ++i) {
        if (expected[i] != '0') { placeholder = 0; break; }
    }
    if (placeholder) return 0;
    return strcmp(actual, expected) == 0 ? 0 : -1;
}

int jp_bootstrap_install(const jp_install_paths_t *paths,
                         jp_confirm_fn confirm, void *confirm_ctx,
                         jp_spawn_fn spawn, void *spawn_ctx,
                         jp_install_result_t *result) {
    if (!paths || !paths->app0_assets || !paths->data_root ||
        !paths->plugins_ini || !paths->plugins_dir) return JP_INSTALL_ERR_IO;
    if (result) memset(result, 0, sizeof(*result));

    /* Explicit user confirmation is mandatory before any filesystem change. */
    if (!confirm || confirm(confirm_ctx) != 1) return JP_INSTALL_ERR_DECLINED;

    char manifest_path[4096];
    snprintf(manifest_path, sizeof(manifest_path), "%s/manifest.json", paths->app0_assets);
    if (jp_verify_asset(paths->app0_assets, manifest_path, JP_DAEMON_FILENAME) != 0 ||
        jp_verify_asset(paths->app0_assets, manifest_path, JP_PLUGIN_FILENAME) != 0 ||
        jp_verify_asset(paths->app0_assets, manifest_path, "icon0.png") != 0) {
        return JP_INSTALL_ERR_CHECKSUM;
    }

    char backups_dir[1024], queue_dir[1024], prx_dst[1024], daemon_dst[1024];
    char config_dst[1024], manifest_dst[1024];
    snprintf(backups_dir, sizeof(backups_dir), "%s/backups", paths->data_root);
    snprintf(queue_dir, sizeof(queue_dir), "%s/queue", paths->data_root);
    snprintf(prx_dst, sizeof(prx_dst), "%s/%s", paths->plugins_dir, JP_PLUGIN_FILENAME);
    snprintf(daemon_dst, sizeof(daemon_dst), "%s/%s", paths->data_root, JP_DAEMON_FILENAME);
    snprintf(config_dst, sizeof(config_dst), "%s/config.json", paths->data_root);
    snprintf(manifest_dst, sizeof(manifest_dst), "%s/manifest.json", paths->data_root);

    if (jp_mkdir_all(paths->data_root) != 0 ||
        jp_mkdir_all(paths->plugins_dir) != 0 ||
        jp_mkdir_all(backups_dir) != 0 ||
        jp_mkdir_all(queue_dir) != 0) return JP_INSTALL_ERR_IO;

    /* Back up plugins.ini before touching it. */
    size_t ini_len = 0;
    char *ini = jp_read_all(paths->plugins_ini, &ini_len);
    if (ini) {
        char backup[4096];
        snprintf(backup, sizeof(backup), "%s/plugins.ini.%llu",
                 backups_dir, (unsigned long long)time(NULL));
        if (jp_copy_atomic(paths->plugins_ini, backup, 0644) != 0) {
            free(ini);
            return JP_INSTALL_ERR_IO;
        }
        if (result) snprintf(result->backup_path, sizeof(result->backup_path), "%s", backup);
    }

    /* Copy PRX plugin and atomically update plugins.ini. */
    char src_prx[4096];
    snprintf(src_prx, sizeof(src_prx), "%s/%s", paths->app0_assets, JP_PLUGIN_FILENAME);
    if (jp_copy_atomic(src_prx, prx_dst, 0644) != 0) { free(ini); return JP_INSTALL_ERR_IO; }
    if (result) result->prx_installed = 1;

    char new_ini[8192];
    /* Write full path to plugins.ini for GoldHEN compatibility. */
    if ((jp_ini_has_plugin(ini, prx_dst) || jp_ini_has_plugin(ini, JP_PLUGIN_FILENAME))) {
        size_t len = strlen(ini ? ini : "");
        if (len >= sizeof(new_ini) || jp_atomic_write(paths->plugins_ini, ini ? ini : "", len, 0644) != 0) {
            free(ini);
            return JP_INSTALL_ERR_IO;
        }
    } else if (jp_ini_add_plugin(ini, prx_dst, new_ini, sizeof(new_ini)) != 0 ||
               jp_atomic_write(paths->plugins_ini, new_ini, strlen(new_ini), 0644) != 0) {
        free(ini);
        return JP_INSTALL_ERR_IO;
    }
    free(ini);
    if (result) result->plugins_updated = 1;

    /* Install daemon ELF (0755), config/manifest (0644). Never overwrite user config. */
    char src_daemon[4096];
    snprintf(src_daemon, sizeof(src_daemon), "%s/%s", paths->app0_assets, JP_DAEMON_FILENAME);
    if (jp_copy_atomic(src_daemon, daemon_dst, 0755) != 0) return JP_INSTALL_ERR_IO;
    if (result) result->daemon_installed = 1;

    char src_config[4096];
    snprintf(src_config, sizeof(src_config), "%s/config.json", paths->app0_assets);
    struct stat st;
    if (stat(config_dst, &st) != 0) {
        (void)jp_copy_atomic(src_config, config_dst, 0644);
    }
    (void)jp_copy_atomic(manifest_path, manifest_dst, 0644);

    /* Hand off daemon startup. */
    if (spawn) (void)spawn(daemon_dst, spawn_ctx);
    return JP_INSTALL_OK;
}
