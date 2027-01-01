#include "installer.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#define JP_MKDIR(p) _mkdir(p)
#else
#include <unistd.h>
#define JP_MKDIR(p) mkdir(p, 0755)
#endif

#if defined(JP_CONSOLE_TARGET) && JP_CONSOLE_TARGET

static void jp_log(const char *fmt, ...) {
    /* Best-effort: make sure common log dirs exist (FTP-visible on PS4). */
    JP_MKDIR("/data");
    JP_MKDIR("/data/jailpanion");
    JP_MKDIR("/user/data");

    const char *paths[] = {
        "/data/jailpanion/bootstrap.log",
        "/user/data/jailpanion-bootstrap.log",
        "/mnt/usb0/jailpanion-bootstrap.log",
        "/mnt/usb1/jailpanion-bootstrap.log"
    };
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);

    time_t now = time(NULL);
    struct tm tmv;
    char ts[32] = "0000-00-00T00:00:00Z";
#if defined(_WIN32)
    gmtime_s(&tmv, &now);
#else
    {
        struct tm *tmp = gmtime(&now);
        if (tmp) tmv = *tmp;
        else memset(&tmv, 0, sizeof(tmv));
    }
#endif
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &tmv);

    printf("[Jailpanion] %s\n", line);
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        FILE *f = fopen(paths[i], "a");
        if (!f) continue;
        fprintf(f, "[%s] %s\n", ts, line);
        fclose(f);
    }
}

typedef struct {
    int accepted;
} jp_console_ctx;

static int jp_console_confirm(void *ctx) {
    /* Running the installed bootstrap app is an explicit user action.
     * The installer still refuses to overwrite without a valid manifest
     * and verified SHA-256 digests for every payload. */
    ((jp_console_ctx *)ctx)->accepted = 1;
    jp_log("confirm: accepted (app launch is explicit user action)");
    return 1;
}

static int jp_console_spawn(const char *daemon_path, void *ctx) {
    (void)ctx;
    jp_log("spawn: requested daemon handoff: %s", daemon_path ? daemon_path : "(null)");
    /* Daemon handoff is environment-specific; payload is installed and ready. */
    return 0;
}

int main(void) {
    jp_log("=== Jailpanion bootstrap v%s starting ===", JP_VERSION);
    jp_console_ctx ctx = {0};
    jp_install_paths_t paths = {
        JP_DEFAULT_APP0_ASSETS,
        JP_DEFAULT_DATA_ROOT,
        JP_DEFAULT_PLUGINS_INI,
        JP_DEFAULT_PLUGINS_DIR
    };
    jp_install_result_t result;
    memset(&result, 0, sizeof(result));
    jp_log("paths: assets=%s data=%s ini=%s plugins=%s", paths.app0_assets_dir,
           paths.data_root, paths.plugins_ini_path, paths.plugins_dir);
    int rc = jp_bootstrap_install(&paths, jp_console_confirm, &ctx,
                                  jp_console_spawn, NULL, &result);
    jp_log("install result: rc=%d prx=%d ini=%d daemon=%d backup=%s", rc,
           result.prx_installed, result.plugins_updated, result.daemon_installed,
           result.backup_path);
    if (rc == JP_INSTALL_ERR_DECLINED) {
        jp_log("install declined; no changes made");
        return 0;
    }
    if (rc == JP_INSTALL_OK) {
        jp_log("install OK");
        return 0;
    }
    jp_log("install FAILED rc=%d", rc);
    return 1;
}

#else

typedef struct {
    int accepted;
} jp_cli_ctx;

static int jp_cli_confirm(void *ctx) {
    return ((jp_cli_ctx *)ctx)->accepted;
}

static int jp_cli_spawn(const char *daemon_path, void *ctx) {
    (void)ctx;
    fprintf(stdout, "handoff:%s\n", daemon_path);
    return 0;
}

int main(int argc, char **argv) {
    jp_cli_ctx ctx = {0};
    const char *app0 = JP_DEFAULT_APP0_ASSETS;
    const char *data = JP_DEFAULT_DATA_ROOT;
    const char *ini = JP_DEFAULT_PLUGINS_INI;
    const char *plugins = JP_DEFAULT_PLUGINS_DIR;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--confirm") == 0) {
            ctx.accepted = 1;
        } else if (strcmp(argv[i], "--assets") == 0 && i + 1 < argc) {
            app0 = argv[++i];
        } else if (strcmp(argv[i], "--data") == 0 && i + 1 < argc) {
            data = argv[++i];
        } else if (strcmp(argv[i], "--plugins-ini") == 0 && i + 1 < argc) {
            ini = argv[++i];
        } else if (strcmp(argv[i], "--plugins-dir") == 0 && i + 1 < argc) {
            plugins = argv[++i];
        }
    }

    jp_install_paths_t paths = {app0, data, ini, plugins};
    jp_install_result_t result;
    int rc = jp_bootstrap_install(&paths, jp_cli_confirm, &ctx,
                                  jp_cli_spawn, NULL, &result);
    if (rc == JP_INSTALL_ERR_DECLINED) {
        fprintf(stdout, "install declined; no changes made\n");
        return 0;
    }
    if (rc != JP_INSTALL_OK) {
        fprintf(stderr, "install failed: %d\n", rc);
        return 1;
    }
    fprintf(stdout, "backup:%s prx:%d ini:%d daemon:%d\n",
            result.backup_path, result.prx_installed,
            result.plugins_updated, result.daemon_installed);
    return 0;
}

#endif
