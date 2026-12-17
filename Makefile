CC      ?= cc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
CPPFLAGS += -Iinclude

all: demo test_json

demo: examples/demo.c src/json.c include/json.h
	$(CC) $(CPPFLAGS) $(CFLAGS) examples/demo.c src/json.c -lm -o demo

test_json: tests/test_json.c src/json.c include/json.h
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_json.c src/json.c -lm -o test_json

test: test_json
	./test_json

clean:
	rm -f demo test_json

.PHONY: all test clean
