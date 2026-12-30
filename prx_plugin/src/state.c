#define _POSIX_C_SOURCE 200809L

#include "state.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static void copy_bounded(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int is_valid_title_id(const char *title_id) {
    if (!title_id) return 0;
    size_t len = strlen(title_id);
    if (len != 9) return 0;
    for (size_t i = 0; i < len; ++i) {
        char c = title_id[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return 0;
    }
    return 1;
}

void jp_state_init(jp_state_t *state) {
    if (!state) return;
    memset(state, 0, sizeof(*state));
    state->session.telemetry.enabled = 0;
    state->updated_at_epoch = (uint64_t)time(NULL);
}

int jp_state_on_launch(jp_state_t *state, const char *title_id,
                       const char *title, uint32_t pid, uint64_t now_epoch) {
    if (!state || !is_valid_title_id(title_id) || pid == 0) return -1;
    if (state->session.active && state->session.pid == pid &&
        strcmp(state->session.title_id, title_id) == 0) {
        return 0;
    }
    int telemetry_enabled = state->session.telemetry.enabled;
    memset(&state->session, 0, sizeof(state->session));
    copy_bounded(state->session.title_id, sizeof(state->session.title_id), title_id);
    copy_bounded(state->session.title, sizeof(state->session.title), title ? title : "");
    state->session.pid = pid;
    state->session.active = 1;
    state->session.started_at_epoch = now_epoch;
    state->session.elapsed_seconds = 0;
    state->session.telemetry.enabled = telemetry_enabled;
    state->updated_at_epoch = now_epoch;
    return 0;
}

int jp_state_on_exit(jp_state_t *state, uint32_t pid, uint64_t now_epoch) {
    if (!state || pid == 0) return -1;
    if (!state->session.active || state->session.pid != pid) return -1;

    uint64_t duration = now_epoch >= state->session.started_at_epoch
                            ? now_epoch - state->session.started_at_epoch
                            : 0;

    jp_recent_entry_t *slot = &state->recent[state->recent_cursor];
    memset(slot, 0, sizeof(*slot));
    slot->recent_ended_at_epoch = now_epoch;
    slot->recent_duration_seconds = duration;
    copy_bounded(slot->recent_title_id, sizeof(slot->recent_title_id), state->session.title_id);
    copy_bounded(slot->recent_title, sizeof(slot->recent_title), state->session.title);
    state->recent_cursor = (state->recent_cursor + 1) % (sizeof(state->recent) / sizeof(state->recent[0]));
    if (state->recent_count < sizeof(state->recent) / sizeof(state->recent[0])) {
        state->recent_count++;
    }

    int telemetry_enabled = state->session.telemetry.enabled;
    memset(&state->session, 0, sizeof(state->session));
    state->session.telemetry.enabled = telemetry_enabled;
    state->updated_at_epoch = now_epoch;
    return 0;
}

void jp_state_set_telemetry_enabled(jp_state_t *state, int enabled) {
    if (!state) return;
    state->session.telemetry.enabled = enabled ? 1 : 0;
    if (!enabled) {
        state->session.telemetry.fps = 0.0;
        state->session.telemetry.frame_ms = 0.0;
    } else {
        state->session.telemetry.fps = 60.0;
        state->session.telemetry.frame_ms = 16.667;
    }
    state->updated_at_epoch = (uint64_t)time(NULL);
}

void jp_state_on_flip(jp_state_t *state, uint64_t now_epoch_us) {
    if (!state || !state->session.active || !state->session.telemetry.enabled) return;
    jp_telemetry_t *t = &state->session.telemetry;
    t->flip_count++;
    /* Exponential moving average of frame interval, clamped to sane bounds. */
    if (t->last_flip_us != 0 && now_epoch_us > t->last_flip_us) {
        double delta_ms = (double)(now_epoch_us - t->last_flip_us) / 1000.0;
        if (delta_ms > 1.0 && delta_ms < 250.0) {
            if (t->frame_ms <= 0.0) {
                t->frame_ms = delta_ms;
            } else {
                t->frame_ms = (t->frame_ms * 0.9) + (delta_ms * 0.1);
            }
            t->fps = t->frame_ms > 0.0 ? 1000.0 / t->frame_ms : 0.0;
        }
    }
    t->last_flip_us = now_epoch_us;
}

void jp_iso8601_utc(uint64_t epoch_seconds, char *out, size_t capacity) {
    if (!out || capacity < 21) return;
    time_t raw = (time_t)epoch_seconds;
    struct tm utc;
    gmtime_r(&raw, &utc);
    strftime(out, capacity, "%Y-%m-%dT%H:%M:%SZ", &utc);
}

static int append_json_string(char *buf, size_t cap, size_t *pos, const char *s) {
    if (*pos >= cap) return -1;
    int n = snprintf(buf + *pos, cap - *pos, "\"");
    if (n < 0 || (size_t)n >= cap - *pos) return -1;
    *pos += (size_t)n;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        char escaped[8];
        size_t elen = 0;
        switch (*p) {
            case '"':  escaped[elen++] = '\\'; escaped[elen++] = '"'; break;
            case '\\': escaped[elen++] = '\\'; escaped[elen++] = '\\'; break;
            case '\b': escaped[elen++] = '\\'; escaped[elen++] = 'b'; break;
            case '\f': escaped[elen++] = '\\'; escaped[elen++] = 'f'; break;
            case '\n': escaped[elen++] = '\\'; escaped[elen++] = 'n'; break;
            case '\r': escaped[elen++] = '\\'; escaped[elen++] = 'r'; break;
            case '\t': escaped[elen++] = '\\'; escaped[elen++] = 't'; break;
            default:
                if (*p < 0x20) {
                    elen = (size_t)snprintf(escaped, sizeof(escaped), "\\u%04x", (unsigned)*p);
                } else {
                    escaped[elen++] = (char)*p;
                }
                break;
        }
        if (*pos + elen >= cap) return -1;
        memcpy(buf + *pos, escaped, elen);
        *pos += elen;
    }
    if (*pos + 1 >= cap) return -1;
    buf[(*pos)++] = '"';
    buf[*pos] = '\0';
    return 0;
}

int jp_state_serialize(const jp_state_t *state, char *buffer, size_t capacity) {
    if (!state || !buffer || capacity < 512) return -1;
    size_t pos = 0;
    char updated[32];
    char started[32];
    uint64_t now = (uint64_t)time(NULL);
    uint64_t elapsed = state->session.active && now >= state->session.started_at_epoch
                           ? now - state->session.started_at_epoch
                           : state->session.elapsed_seconds;
    jp_iso8601_utc(state->updated_at_epoch, updated, sizeof(updated));
    jp_iso8601_utc(state->session.started_at_epoch, started, sizeof(started));

    int n = snprintf(buffer, capacity,
        "{\"schema_version\":\"" JP_STATE_SCHEMA_VERSION "\",\"version\":\"" JP_VERSION "\","
        "\"updated_at\":\"%s\",\"session\":{\"active\":%s,\"title_id\":\"%s\",\"title\":",
        updated, state->session.active ? "true" : "false", state->session.title_id);
    if (n < 0 || (size_t)n >= capacity) return -1;
    pos = (size_t)n;
    if (append_json_string(buffer, capacity, &pos, state->session.title) != 0) return -1;

    n = snprintf(buffer + pos, capacity - pos,
        ",\"pid\":%u,\"started_at\":\"%s\",\"elapsed_seconds\":%llu,"
        "\"telemetry\":{\"enabled\":%s,\"fps\":%.2f,\"frame_ms\":%.3f,\"flip_count\":%llu}},"
        "\"daemon\":{\"port\":49026,\"uptime_seconds\":0,\"transport\":\"lan\",\"upnp_enabled\":false},"
        "\"thermals\":{\"cpu_c\":0.0,\"gpu_c\":0.0},\"recent\":[",
        state->session.pid, started,
        (unsigned long long)elapsed,
        state->session.telemetry.enabled ? "true" : "false",
        state->session.telemetry.fps, state->session.telemetry.frame_ms,
        (unsigned long long)state->session.telemetry.flip_count);
    if (n < 0 || (size_t)n >= capacity - pos) return -1;
    pos += (size_t)n;

    /* Most recent first, deterministic ordering. */
    for (size_t k = 0; k < state->recent_count; ++k) {
        size_t idx = (state->recent_cursor + state->recent_count - 1 - k) %
                     (sizeof(state->recent) / sizeof(state->recent[0]));
        const jp_recent_entry_t *r = &state->recent[idx];
        char ended[32];
        jp_iso8601_utc(r->recent_ended_at_epoch, ended, sizeof(ended));
        if (k > 0) {
            if (pos + 1 >= capacity) return -1;
            buffer[pos++] = ',';
        }
        n = snprintf(buffer + pos, capacity - pos,
            "{\"title_id\":\"%s\",\"title\":", r->recent_title_id);
        if (n < 0 || (size_t)n >= capacity - pos) return -1;
        pos += (size_t)n;
        if (append_json_string(buffer, capacity, &pos, r->recent_title) != 0) return -1;
        n = snprintf(buffer + pos, capacity - pos,
            ",\"ended_at\":\"%s\",\"duration_seconds\":%llu}",
            ended, (unsigned long long)r->recent_duration_seconds);
        if (n < 0 || (size_t)n >= capacity - pos) return -1;
        pos += (size_t)n;
    }
    if (pos + 2 >= capacity) return -1;
    buffer[pos++] = ']';
    buffer[pos++] = '}';
    buffer[pos] = '\0';
    return (int)pos;
}

int jp_state_write_atomic(const jp_state_t *state, const char *path) {
    if (!state || !path || !*path) return -1;
    char json[8192];
    if (jp_state_serialize(state, json, sizeof(json)) < 0) return -1;

    size_t plen = strlen(path);
    if (plen + 12 > 4096) return -1;
    char tmp[4096];
    memcpy(tmp, path, plen);
    memcpy(tmp + plen, ".tmpXXXXXX", 11);

    int fd = mkstemp(tmp);
    if (fd < 0) return -1;
    if (fchmod(fd, 0644) != 0) { close(fd); unlink(tmp); return -1; }

    size_t total = strlen(json);
    size_t written = 0;
    while (written < total) {
        ssize_t n = write(fd, json + written, total - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd);
            unlink(tmp);
            return -1;
        }
        written += (size_t)n;
    }
    if (fsync(fd) != 0) { close(fd); unlink(tmp); return -1; }
    if (close(fd) != 0) { unlink(tmp); return -1; }
    if (rename(tmp, path) != 0) { unlink(tmp); return -1; }
    return 0;
}

int jp_state_send_ipc(const char *json, const char *socket_path) {
    if (!json || !socket_path || !*socket_path) return -1;
    int fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    size_t len = strlen(socket_path);
    if (len >= sizeof(addr.sun_path)) { close(fd); return -1; }
    memcpy(addr.sun_path, socket_path, len + 1);
    ssize_t sent = sendto(fd, json, strlen(json), 0,
                          (struct sockaddr *)&addr, (socklen_t)sizeof(addr));
    int rc = (sent == (ssize_t)strlen(json)) ? 0 : -1;
    close(fd);
    return rc;
}
