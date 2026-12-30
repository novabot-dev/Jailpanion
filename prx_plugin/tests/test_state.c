#define _POSIX_C_SOURCE 200809L

#include "state.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void test_launch_and_serialize(void) {
    jp_state_t st;
    jp_state_init(&st);
    assert(jp_state_on_launch(&st, "JPBN00001", "Orbital Kitchen", 4210, 1767200000ULL) == 0);
    assert(st.session.active == 1);
    assert(strcmp(st.session.title_id, "JPBN00001") == 0);
    assert(st.session.pid == 4210);

    char json[8192];
    assert(jp_state_serialize(&st, json, sizeof(json)) > 0);
    assert(strstr(json, "\"schema_version\":\"1.0\"") != NULL);
    assert(strstr(json, "\"title_id\":\"JPBN00001\"") != NULL);
    assert(strstr(json, "\"pid\":4210") != NULL);
    assert(strstr(json, "\"upnp_enabled\":false") != NULL);

    char started[32];
    jp_iso8601_utc(st.session.started_at_epoch, started, sizeof(started));
    assert(strcmp(started, "2025-12-31T16:53:20Z") == 0);
}

static void test_invalid_title_id_and_exit(void) {
    jp_state_t st;
    jp_state_init(&st);
    assert(jp_state_on_launch(&st, "bad", "Bad", 1, 100) == -1);
    assert(jp_state_on_exit(&st, 999, 200) == -1);
    assert(jp_state_on_launch(&st, "JPBN00009", "Tile Works", 777, 1000) == 0);
    assert(jp_state_on_exit(&st, 777, 1400) == 0);
    assert(st.session.active == 0);
    assert(st.recent_count == 1);
    assert(st.recent[0].recent_duration_seconds == 400);
}

static void test_telemetry_flips(void) {
    jp_state_t st;
    jp_state_init(&st);
    assert(jp_state_on_launch(&st, "JPBN00001", "Orbital Kitchen", 4210, 1000) == 0);
    jp_state_set_telemetry_enabled(&st, 1);
    jp_state_on_flip(&st, 1000000ULL);
    jp_state_on_flip(&st, 1016667ULL);
    jp_state_on_flip(&st, 1033334ULL);
    assert(st.session.telemetry.flip_count == 3);
    assert(st.session.telemetry.frame_ms > 0.0);
    assert(st.session.telemetry.fps > 0.0);
    jp_state_set_telemetry_enabled(&st, 0);
    assert(st.session.telemetry.enabled == 0);
    assert(st.session.telemetry.fps == 0.0);
}

static void test_atomic_write(void) {
    char path[] = "jp_state_test_XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    unlink(path);

    jp_state_t st;
    jp_state_init(&st);
    assert(jp_state_on_launch(&st, "JPBN00001", "Orbital Kitchen", 4210, 1767200000ULL) == 0);
    assert(jp_state_write_atomic(&st, path) == 0);

    FILE *fp = fopen(path, "rb");
    assert(fp != NULL);
    char buf[8192] = {0};
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    assert(n > 0);
    assert(strstr(buf, "\"title\":\"Orbital Kitchen\"") != NULL);
    unlink(path);
}

int main(void) {
    test_launch_and_serialize();
    test_invalid_title_id_and_exit();
    test_telemetry_flips();
    test_atomic_write();
    puts("prx_plugin: all state tests passed");
    return 0;
}
