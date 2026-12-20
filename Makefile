CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Wpedantic -g -fsanitize=address,undefined
INC      = -Iengine/include
LIB      = engine/src/btree.c engine/src/sql.c engine/src/planner.c

.PHONY: test repl run clean
test: build/test_btree build/test_sql build/test_planner
	./build/test_btree
	./build/test_sql
	./build/test_planner

build/test_btree: engine/src/btree.c engine/tests/test_btree.c | build
	$(CC) $(CFLAGS) $(INC) $^ -o $@

build/test_sql: engine/src/sql.c engine/tests/test_sql.c | build
	$(CC) $(CFLAGS) $(INC) $^ -o $@

build/test_planner: engine/src/sql.c engine/src/planner.c engine/tests/test_planner.c | build
	$(CC) $(CFLAGS) $(INC) $^ -o $@ -lm

repl: build/querylab-repl

build/querylab-repl: $(LIB) engine/src/repl.c | build
	$(CC) -std=c11 -O2 -Wall -Wextra $(INC) $^ -o $@ -lm

run: repl
	node tools/server.js

build:
	mkdir -p build

clean:
	rm -rf build
