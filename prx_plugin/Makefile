CC ?= cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Werror -fPIC
LDFLAGS ?=
INCLUDES := -Iinclude

.PHONY: all prx host test clean

ifeq ($(JP_CONSOLE_TARGET),1)
all: prx
else
all: host
endif

prx: build/jailpanion_status.prx
host: build/jailpanion_status.prx build/jailpanion_status_host

build/jailpanion_status.prx: src/state.c src/status_plugin.c include/state.h include/status_shared.h include/console_shim.h
	mkdir -p build
ifeq ($(JP_CONSOLE_TARGET),1)
	$(CC) $(CFLAGS) -DJP_CONSOLE_TARGET=1 $(INCLUDES) -shared -nostartfiles -o $@ src/state.c src/status_plugin.c $(LDFLAGS)
else
	$(CC) $(CFLAGS) $(INCLUDES) -shared -o $@ src/state.c src/status_plugin.c $(LDFLAGS) -lpthread
endif

build/jailpanion_status_host: src/state.c src/status_plugin.c include/state.h include/status_shared.h include/console_shim.h
	mkdir -p build
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ src/state.c src/status_plugin.c $(LDFLAGS) -lpthread

test: build/test_state
	./build/test_state

build/test_state: tests/test_state.c src/state.c include/state.h include/status_shared.h
	mkdir -p build
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ tests/test_state.c src/state.c -lpthread

clean:
	rm -rf build
