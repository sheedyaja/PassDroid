CC      ?= cc
ARMBIN  ?= arm-linux-gnueabihf-gcc
CFLAGS  += -std=c11 -Wall -Wextra -pedantic -O2
LDLIBS  += -lm

all: passport-touchpadd test_gesture

passport-touchpadd: main.o gesture.o
	$(CC) $(CFLAGS) -o $@ main.o gesture.o $(LDLIBS)

test_gesture: test_gesture.o gesture.o
	$(CC) $(CFLAGS) -o $@ test_gesture.o gesture.o $(LDLIBS)

test: test_gesture
	./test_gesture

# Bonus cross build: static armhf binary, only if a cross compiler exists.
armhf:
	@command -v $(ARMBIN) >/dev/null 2>&1 || { \
		echo "no $(ARMBIN) on PATH; skipping armhf build"; exit 1; }
	$(ARMBIN) $(CFLAGS) -static -o passport-touchpadd-armhf main.c gesture.c $(LDLIBS)

clean:
	rm -f *.o passport-touchpadd test_gesture passport-touchpadd-armhf

.PHONY: all test armhf clean
