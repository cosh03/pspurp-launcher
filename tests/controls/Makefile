# Host tests for the shared controls parser: make -C tests/controls
CC ?= cc
test: test_controls
	./test_controls
test_controls: test_controls.c ../../src/pspurp_controls.c ../../src/pspurp_controls.h ../../src/pspurp_controls_presets.h
	$(CC) -std=c99 -Wall -Wextra -Wno-unused-parameter -D_DEFAULT_SOURCE -g -fsanitize=address,undefined -o $@ test_controls.c ../../src/pspurp_controls.c
	g++ -x c++ -fsyntax-only -Wall ../../src/pspurp_controls.c   # the fake08 copy compiles as C++
clean:
	rm -f test_controls
.PHONY: test clean
