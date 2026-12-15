# SPDX-License-Identifier: GPL-3.0-or-later
# Host build of the pure key logic and its test. Works on macOS and Linux (no Linux headers needed).
# The daemon itself (main.c) needs Linux headers: it is built by Android.bp, or here with `make daemon` on Linux.
CC      ?= cc
CFLAGS  += -std=c11 -Wall -Wextra -pedantic -O2

all: test_keylogic

test_keylogic: test_keylogic.o keylogic.o
	$(CC) $(CFLAGS) -o $@ test_keylogic.o keylogic.o

test: test_keylogic
	./test_keylogic

daemon: main.o keylogic.o
	$(CC) $(CFLAGS) -o passport-keysd main.o keylogic.o

clean:
	rm -f *.o test_keylogic passport-keysd

.PHONY: all test daemon clean
