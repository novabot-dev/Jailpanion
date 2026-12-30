#include "installer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(JP_CONSOLE_TARGET) && JP_CONSOLE_TARGET
#include <ps4/system.h>
#include <ps4/dialog.h>

typedef struct {
    int accepted;
} jp_dialog_ctx;

static int jp_console_confirm(void *ctx) {
    jp_dialog_ctx *d = (jp_dialog_ctx *)ctx;
    /* Explicit user confirmation: "Install Jailpanion daemon and status plugin?" */
    int result = sceMsgDialogUserMessage(
        "Install Jailpanion " JP_VERSION "?\n\n"
        "This backs up plugins.ini, installs the status plugin and console daemon, "
        "and enables local state reporting.",
        0, NULL);
    d->accepted = (result == 0);
    return d->accepted;
}

static int jp_console_spawn(const char *daemon_path, void *ctx) {
    (void)ctx;
    /* Hand off to the installed ELF payload without blocking the installer. */
    return sceKernelSpawnProcess(daemon_path, 0, NULL);
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    jp_dialog_ctx dialog = {0};
    jp_install_paths_t paths = {
        JP_DEFAULT_APP0_ASSETS,
        JP_DEFAULT_DATA_ROOT,
        JP_DEFAULT_PLUGINS_INI,
        JP_DEFAULT_PLUGINS_DIR
    };
    jp_install_result_t result;
    int rc = jp_bootstrap_install(&paths, jp_console_confirm, &dialog,
                                  jp_console_spawn, NULL, &result);
    if (rc == JP_INSTALL_ERR_DECLINED) return 0;
    return rc == JP_INSTALL_OK ? 0 : 1;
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
