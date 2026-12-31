#ifndef JAILPANION_INSTALLER_H
#define JAILPANION_INSTALLER_H

#include <stddef.h>

#define JP_VERSION "0.1.0"
#define JP_DEFAULT_APP0_ASSETS "/app0/assets"
#define JP_DEFAULT_DATA_ROOT "/data/jailpanion"
#define JP_DEFAULT_PLUGINS_INI "/data/GoldHEN/plugins.ini"
#define JP_DEFAULT_PLUGINS_DIR "/data/GoldHEN/plugins"
#define JP_PLUGIN_FILENAME "jailpanion_status.prx"
#define JP_DAEMON_FILENAME "jailpaniond.elf"

typedef struct {
    const char *app0_assets;
    const char *data_root;
    const char *plugins_ini;
    const char *plugins_dir;
} jp_install_paths_t;

typedef int (*jp_confirm_fn)(void *ctx);
typedef int (*jp_spawn_fn)(const char *daemon_path, void *ctx);

typedef struct {
    char backup_path[8192];
    int plugins_updated;
    int prx_installed;
    int daemon_installed;
} jp_install_result_t;

#define JP_INSTALL_OK 0
#define JP_INSTALL_ERR_DECLINED -2
#define JP_INSTALL_ERR_IO -3
#define JP_INSTALL_ERR_CHECKSUM -4

int jp_ini_has_plugin(const char *content, const char *plugin_name);
int jp_ini_add_plugin(const char *content, const char *plugin_name,
                      char *out, size_t capacity);
int jp_bootstrap_install(const jp_install_paths_t *paths,
                         jp_confirm_fn confirm, void *confirm_ctx,
                         jp_spawn_fn spawn, void *spawn_ctx,
                         jp_install_result_t *result);

#endif /* JAILPANION_INSTALLER_H */
