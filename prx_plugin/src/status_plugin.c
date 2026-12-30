#define _POSIX_C_SOURCE 200809L

/*
 * jailpanion_status.prx - GoldHEN PRX status plugin.
 *
 * Tracks live title launch/exit, title_id, pid, monotonic session timer, and
 * optional frame/flip telemetry. Publishes state atomically to
 * /data/jailpanion/state.json and emits IPC datagrams to the local daemon
 * socket /data/jailpanion/ipc.sock.
 */
#include "console_shim.h"
#include "state.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static jp_state_t g_state;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static const char *g_state_path = JP_DEFAULT_STATE_PATH;
static const char *g_ipc_path = JP_DEFAULT_IPC_SOCKET;

static uint64_t jp_now_seconds(void) {
    return (uint64_t)time(NULL);
}

static uint64_t jp_now_microseconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000ULL);
}

static void jp_publish_locked(void) {
    char json[8192];
    if (jp_state_serialize(&g_state, json, sizeof(json)) < 0) return;
    (void)jp_state_write_atomic(&g_state, g_state_path);
    (void)jp_state_send_ipc(json, g_ipc_path);
}

/* Exported so the GoldHEN plugin host can attach lifecycle / flip hooks. */
JP_PLUGIN_EXPORT
int jp_plugin_on_process_start(const char *title_id, const char *title, uint32_t pid) {
    pthread_mutex_lock(&g_lock);
    int rc = jp_state_on_launch(&g_state, title_id, title, pid, jp_now_seconds());
    if (rc == 0) jp_publish_locked();
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int jp_plugin_on_process_exit(uint32_t pid) {
    pthread_mutex_lock(&g_lock);
    int rc = jp_state_on_exit(&g_state, pid, jp_now_seconds());
    if (rc == 0) jp_publish_locked();
    pthread_mutex_unlock(&g_lock);
    return rc;
}

void jp_plugin_on_flip(void) {
    pthread_mutex_lock(&g_lock);
    if (g_state.session.telemetry.enabled) {
        jp_state_on_flip(&g_state, jp_now_microseconds());
        jp_publish_locked();
    }
    pthread_mutex_unlock(&g_lock);
}

void jp_plugin_set_telemetry(int enabled) {
    pthread_mutex_lock(&g_lock);
    jp_state_set_telemetry_enabled(&g_state, enabled);
    jp_publish_locked();
    pthread_mutex_unlock(&g_lock);
}

#if defined(JP_CONSOLE_TARGET) && JP_CONSOLE_TARGET

/* GoldHEN plugin entry point. Hooks are installed by the loader at start. */
JP_PLUGIN_EXPORT int module_start(size_t argc, const void *args) {
    (void)argc;
    (void)args;
    pthread_mutex_lock(&g_lock);
    jp_state_init(&g_state);
    jp_publish_locked();
    pthread_mutex_unlock(&g_lock);

    /* GoldHEN invokes process lifecycle hooks from the plugin host. */
    return 0;
}

JP_PLUGIN_EXPORT int module_stop(size_t argc, const void *args) {
    (void)argc;
    (void)args;
    pthread_mutex_lock(&g_lock);
    char json[8192];
    if (jp_state_serialize(&g_state, json, sizeof(json)) >= 0) {
        (void)jp_state_write_atomic(&g_state, g_state_path);
    }
    pthread_mutex_unlock(&g_lock);
    return 0;
}

#else

/* Portable host harness: stdin command protocol used by validation tests. */
int main(int argc, char **argv) {
    if (argc > 1) g_state_path = argv[1];
    if (argc > 2) g_ipc_path = argv[2];
    jp_state_init(&g_state);
    jp_publish_locked();

    char line[1024];
    while (fgets(line, sizeof(line), stdin)) {
        char cmd[32] = {0};
        char arg1[256] = {0};
        char arg2[256] = {0};
        int n = sscanf(line, "%31s %255s %255s", cmd, arg1, arg2);
        if (n < 1) continue;
        if (strcmp(cmd, "launch") == 0 && n >= 3) {
            (void)jp_plugin_on_process_start(arg1, arg2, 4210);
        } else if (strcmp(cmd, "exit") == 0 && n >= 2) {
            (void)jp_plugin_on_process_exit((uint32_t)strtoul(arg1, NULL, 10));
        } else if (strcmp(cmd, "telemetry") == 0 && n >= 2) {
            jp_plugin_set_telemetry(strcmp(arg1, "on") == 0);
        } else if (strcmp(cmd, "flip") == 0) {
            jp_plugin_on_flip();
        } else if (strcmp(cmd, "flush") == 0) {
            pthread_mutex_lock(&g_lock);
            jp_publish_locked();
            pthread_mutex_unlock(&g_lock);
        } else if (strcmp(cmd, "quit") == 0) {
            break;
        }
    }
    return 0;
}

#endif
