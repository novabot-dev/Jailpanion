#define _POSIX_C_SOURCE 200809L

#include "installer.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    int confirm;
    int spawned;
} jp_test_ctx;

static int confirm_cb(void *ctx) { return ((jp_test_ctx *)ctx)->confirm; }
static int spawn_cb(const char *path, void *ctx) {
    (void)path;
    ((jp_test_ctx *)ctx)->spawned++;
    return 0;
}

static void write_file(const char *path, const char *text, mode_t mode) {
    FILE *f = fopen(path, "wb");
    assert(f != NULL);
    fputs(text, f);
    fclose(f);
    assert(chmod(path, mode) == 0);
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    assert(f != NULL);
    assert(fseek(f, 0, SEEK_END) == 0);
    long n = ftell(f);
    assert(n >= 0);
    assert(fseek(f, 0, SEEK_SET) == 0);
    char *buf = (char *)malloc((size_t)n + 1);
    assert(buf != NULL);
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = '\0';
    fclose(f);
    return buf;
}

static size_t count_occurrences(const char *haystack, const char *needle) {
    size_t count = 0;
    const char *p = haystack;
    while ((p = strstr(p, needle)) != NULL) { count++; p += strlen(needle); }
    return count;
}

int main(void) {
    char root[] = "jp_bootstrap_test_XXXXXX";
    assert(mkdtemp(root) != NULL);

    char assets[2048], data[2048], plugins_dir[2048], ini_path[2048], backups[4096];
    snprintf(assets, sizeof(assets), "%s/app0/assets", root);
    snprintf(data, sizeof(data), "%s/data/jailpanion", root);
    snprintf(plugins_dir, sizeof(plugins_dir), "%s/data/GoldHEN/plugins", root);
    snprintf(ini_path, sizeof(ini_path), "%s/data/GoldHEN/plugins.ini", root);
    snprintf(backups, sizeof(backups), "%s/backups", data);
    char app0[2048], goldhen[2048], data_parent[2048];
    snprintf(app0, sizeof(app0), "%s/app0", root);
    snprintf(data_parent, sizeof(data_parent), "%s/data", root);
    snprintf(goldhen, sizeof(goldhen), "%s/data/GoldHEN", root);
    assert(mkdir(app0, 0755) == 0);
    assert(mkdir(assets, 0755) == 0);
    assert(mkdir(data_parent, 0755) == 0);
    assert(mkdir(goldhen, 0755) == 0);

    const char *manifest =
        "{\"name\":\"Jailpanion Bootstrap\",\"version\":\"0.1.0\","
        "\"title_id\":\"JPBN00001\",\"assets\":["
        "{\"source\":\"jailpaniond.elf\",\"target\":\"/data/jailpanion/jailpaniond.elf\",\"mode\":\"0755\",\"sha256\":\"";
    char full_manifest[2048];
    snprintf(full_manifest, sizeof(full_manifest),
        "%s0000000000000000000000000000000000000000000000000000000000000000\"},"
        "{\"source\":\"jailpanion_status.prx\",\"target\":\"/data/GoldHEN/plugins/jailpanion_status.prx\",\"mode\":\"0644\",\"sha256\":"
        "\"0000000000000000000000000000000000000000000000000000000000000000\"},"
        "{\"source\":\"icon0.png\",\"target\":\"/app0/icon0.png\",\"mode\":\"0644\",\"sha256\":"
        "\"0000000000000000000000000000000000000000000000000000000000000000\"}],"
        "\"install_steps\":[\"confirm\",\"backup\",\"copy\",\"update\",\"spawn\"]}", manifest);

    write_file(ini_path, "existing.prx\n", 0644);

    char p[2048];
    snprintf(p, sizeof(p), "%s/jailpaniond.elf", assets);
    write_file(p, "ELF", 0644);
    snprintf(p, sizeof(p), "%s/jailpanion_status.prx", assets);
    write_file(p, "PRX", 0644);
    snprintf(p, sizeof(p), "%s/icon0.png", assets);
    write_file(p, "PNG", 0644);
    snprintf(p, sizeof(p), "%s/config.json", assets);
    write_file(p, "{\"port\":49026}", 0644);
    snprintf(p, sizeof(p), "%s/manifest.json", assets);
    write_file(p, full_manifest, 0644);

    jp_install_paths_t paths = {assets, data, ini_path, plugins_dir};
    jp_install_result_t result;
    jp_test_ctx ctx = {0, 0};

    /* Declined: must not change anything. */
    assert(jp_bootstrap_install(&paths, confirm_cb, &ctx, spawn_cb, &ctx, &result) == JP_INSTALL_ERR_DECLINED);
    char *ini = read_file(ini_path);
    assert(strcmp(ini, "existing.prx\n") == 0);
    free(ini);
    assert(ctx.spawned == 0);

    /* Confirmed: backup, PRX install, atomic INI update, daemon 0755, handoff. */
    ctx.confirm = 1;
    assert(jp_bootstrap_install(&paths, confirm_cb, &ctx, spawn_cb, &ctx, &result) == JP_INSTALL_OK);
    assert(ctx.spawned == 1);
    assert(result.plugins_updated == 1 && result.prx_installed == 1 && result.daemon_installed == 1);
    assert(result.backup_path[0] != '\0');
    ini = read_file(ini_path);
    assert(count_occurrences(ini, JP_PLUGIN_FILENAME) == 1);
    assert(strstr(ini, "existing.prx\n") != NULL);
    free(ini);

    char *backup = read_file(result.backup_path);
    assert(strcmp(backup, "existing.prx\n") == 0);
    free(backup);

    snprintf(p, sizeof(p), "%s/jailpaniond.elf", data);
    struct stat st;
    assert(stat(p, &st) == 0);
    assert((st.st_mode & 0111) != 0);

    /* Idempotency + user config preservation. */
    snprintf(p, sizeof(p), "%s/config.json", data);
    write_file(p, "{\"port\":49100}", 0644);
    assert(jp_bootstrap_install(&paths, confirm_cb, &ctx, spawn_cb, &ctx, &result) == JP_INSTALL_OK);
    ini = read_file(ini_path);
    assert(count_occurrences(ini, JP_PLUGIN_FILENAME) == 1);
    free(ini);
    char *cfg = read_file(p);
    assert(strcmp(cfg, "{\"port\":49100}") == 0);
    free(cfg);

    puts("pkg_bootstrap: all installer tests passed");
    return 0;
}
