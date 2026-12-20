CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Wpedantic -g -fsanitize=address,undefined
INC      = -Iengine/include
SRC      = $(wildcard engine/src/*.c)

.PHONY: test clean
test: build/test_btree
	./build/test_btree

build/test_btree: $(SRC) engine/tests/test_btree.c | build
	$(CC) $(CFLAGS) $(INC) $^ -o $@

build:
	mkdir -p build

clean:
	rm -rf build
