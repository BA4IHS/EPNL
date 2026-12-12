# EPNL - Embedded PROFINET Library
#
# Usage:
#   make            build build/libepnl.a
#   make clean      remove build outputs
#
# On Windows with MinGW-w64, use mingw32-make.

CC      ?= gcc
AR      ?= ar
CFLAGS  ?= -std=c99 -Wall -Wextra -Werror -pedantic -O2
CPPFLAGS += -Iinclude -Isrc/config/generated

ifeq ($(OS),Windows_NT)
SHELL  := cmd.exe
MKDIR  := mkdir
RMDIR  := rmdir /s /q
else
MKDIR  := mkdir -p
RMDIR  := rm -rf
endif

CORE_SRCS := $(wildcard src/core/*.c)
CFG_SRCS  := $(wildcard src/config/generated/*.c)
OBJS      := $(patsubst src/core/%.c,build/%.o,$(CORE_SRCS)) \
             $(patsubst src/config/generated/%.c,build/%.o,$(CFG_SRCS))

all: build/libepnl.a

build:
	-@$(MKDIR) build

build/%.o: src/core/%.c | build
	$(CC) $(CFLAGS) $(CPPFLAGS) -c $< -o $@

build/%.o: src/config/generated/%.c | build
	$(CC) $(CFLAGS) $(CPPFLAGS) -c $< -o $@

build/libepnl.a: $(OBJS)
	$(AR) rcs $@ $^

clean:
	-@$(RMDIR) build

.PHONY: all clean
