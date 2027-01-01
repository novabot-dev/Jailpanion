#include <stdio.h>
#include <time.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define JP_MKDIR(p) _mkdir(p)
#else
#define JP_MKDIR(p) mkdir(p, 0755)
#endif

static void log_line(const char *msg) {
    const char *paths[] = {
        "/data/jailpanion/hello.log",
        "/user/data/jailpanion-hello.log",
        "/mnt/usb0/jailpanion-hello.log",
        "/mnt/usb1/jailpanion-hello.log"
    };
    JP_MKDIR("/data");
    JP_MKDIR("/data/jailpanion");
    JP_MKDIR("/user/data");
    time_t now = time(NULL);
    struct tm tmv;
    char ts[32] = "0000-00-00T00:00:00Z";
#if defined(_WIN32)
    gmtime_s(&tmv, &now);
#else
    {
        struct tm *tmp = gmtime(&now);
        if (tmp) tmv = *tmp;
    }
#endif
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &tmv);
    printf("[JailpanionHello] %s\n", msg);
    for (int i = 0; i < 4; ++i) {
        FILE *f = fopen(paths[i], "a");
        if (!f) continue;
        fprintf(f, "[%s] %s\n", ts, msg);
        fclose(f);
    }
}

int main(void) {
    log_line("hello from Jailpanion bootstrap test eboot (13.52-only test build)");
    log_line("if you can see this file, eboot/PKG boot works");
    return 0;
}
