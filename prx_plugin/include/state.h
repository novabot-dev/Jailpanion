#ifndef JAILPANION_STATE_H
#define JAILPANION_STATE_H

#include "status_shared.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    jp_session_t session;
    jp_recent_entry_t recent[8];
    size_t recent_count;
    size_t recent_cursor;
    uint64_t updated_at_epoch;
} jp_state_t;

void jp_state_init(jp_state_t *state);

/* Returns 0 on success, -1 on invalid input. */
int jp_state_on_launch(jp_state_t *state, const char *title_id,
                       const char *title, uint32_t pid, uint64_t now_epoch);
int jp_state_on_exit(jp_state_t *state, uint32_t pid, uint64_t now_epoch);
void jp_state_set_telemetry_enabled(jp_state_t *state, int enabled);
void jp_state_on_flip(jp_state_t *state, uint64_t now_epoch_us);

/* Serializes to JSON matching schemas/state.schema.json. Returns bytes written or -1. */
int jp_state_serialize(const jp_state_t *state, char *buffer, size_t capacity);

/* tmp -> fsync -> rename atomic write. Returns 0 on success, -1 on failure. */
int jp_state_write_atomic(const jp_state_t *state, const char *path);

/* Sends a single JSON datagram/line over a local Unix domain socket. */
int jp_state_send_ipc(const char *json, const char *socket_path);

/* Formats an ISO-8601 UTC timestamp from an epoch in seconds. */
void jp_iso8601_utc(uint64_t epoch_seconds, char *out, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif /* JAILPANION_STATE_H */
