CORE := ../components/bmscore
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -I$(CORE)/include
SRCS := bms_bridge.c $(CORE)/daly.c $(CORE)/pylon.c $(CORE)/limits.c $(CORE)/bridge.c

build/bms-bridge: $(SRCS) $(wildcard $(CORE)/include/*.h)
	mkdir -p build
	$(CC) $(CFLAGS) $(SRCS) -o $@ -lm

clean:
	rm -rf build

.PHONY: clean
