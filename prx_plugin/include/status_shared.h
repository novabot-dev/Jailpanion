#ifndef JAILPANION_STATUS_SHARED_H
#define JAILPANION_STATUS_SHARED_H

#include <stdint.h>

#define JP_STATE_SCHEMA_VERSION "1.0"
#define JP_VERSION "0.1.1"
#define JP_DEFAULT_IPC_SOCKET "/data/jailpanion/ipc.sock"
#define JP_DEFAULT_STATE_PATH "/data/jailpanion/state.json"

typedef struct {
    int enabled;
    double fps;
    double frame_ms;
    uint64_t flip_count;
    uint64_t last_flip_us; /* private EMA timing state, not serialized */
} jp_telemetry_t;

typedef struct {
    int active;
    char title_id[16];
    char title[256];
    uint32_t pid;
    uint64_t started_at_epoch;
    uint64_t elapsed_seconds;
    jp_telemetry_t telemetry;
} jp_session_t;

typedef struct {
    uint64_t recent_ended_at_epoch;
    uint64_t recent_duration_seconds;
    char recent_title_id[16];
    char recent_title[256];
} jp_recent_entry_t;

#endif /* JAILPANION_STATUS_SHARED_H */
