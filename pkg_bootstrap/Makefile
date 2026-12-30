CC ?= cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Werror
INCLUDES := -Iinclude

.PHONY: all test clean

all: build/bootstrap_installer

build/bootstrap_installer: src/installer.c src/sha256.c src/main.c include/installer.h include/sha256.h
	mkdir -p build
ifeq ($(JP_CONSOLE_TARGET),1)
	$(CC) $(CFLAGS) -DJP_CONSOLE_TARGET=1 $(INCLUDES) -o $@ src/installer.c src/sha256.c src/main.c
else
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ src/installer.c src/sha256.c src/main.c
endif

test: build/test_installer
	./build/test_installer

build/test_installer: tests/test_installer.c src/installer.c src/sha256.c include/installer.h include/sha256.h
	mkdir -p build
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ tests/test_installer.c src/installer.c src/sha256.c

clean:
	rm -rf build
