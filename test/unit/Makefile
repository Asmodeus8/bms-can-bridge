UNITY ?= $(IDF_PATH)/components/unity/unity/src
CORE := ../../components/bmscore
CFLAGS := -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -Wconversion -Wno-sign-conversion -O1 -g -fsanitize=address,undefined \
	-fno-sanitize-recover=all -DUNITY_INCLUDE_FLOAT -I$(UNITY) -I$(CORE)/include -I.
SRCS := test_main.c test_daly.c test_pylon.c test_limits.c test_bridge.c \
	$(CORE)/daly.c $(CORE)/pylon.c $(CORE)/limits.c $(CORE)/bridge.c $(UNITY)/unity.c

build/unit_tests: $(SRCS) $(wildcard $(CORE)/include/*.h) helpers.h
	mkdir -p build
	$(CC) $(CFLAGS) $(SRCS) -o $@ -lm

test: build/unit_tests
	./build/unit_tests

clean:
	rm -rf build

.PHONY: test clean
