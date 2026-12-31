CXX ?= g++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra -pthread -Iinclude
JP_USE_SQLITE ?= 1

ifeq ($(JP_USE_SQLITE),1)
CXXFLAGS += -DJP_USE_SQLITE=1
LDLIBS += -lsqlite3
endif

CPP_SRCS := $(wildcard src/*.cpp)
HDRS := $(wildcard include/*.hpp)

.PHONY: all test clean

all: build/jailpaniond.elf

build/jailpaniond.elf: $(CPP_SRCS) $(HDRS)
	mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ $(CPP_SRCS) $(LDLIBS)

test: build/test_daemon
	./build/test_daemon

build/test_daemon: tests/test_daemon.cpp $(filter-out src/main.cpp,$(CPP_SRCS)) $(HDRS)
	mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ tests/test_daemon.cpp $(filter-out src/main.cpp,$(CPP_SRCS)) $(LDLIBS)

clean:
	rm -rf build
