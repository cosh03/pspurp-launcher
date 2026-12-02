# Host tests for the shared controls parser + editor model: make -C tests/controls
CC ?= cc
TFLAGS = -std=c99 -Wall -Wextra -Wno-unused-parameter -D_DEFAULT_SOURCE -g -fsanitize=address,undefined
test: test_controls test_ctl_edit
	./test_controls
	./test_ctl_edit
test_controls: test_controls.c ../../src/pspurp_controls.c ../../src/pspurp_controls.h ../../src/pspurp_controls_presets.h
	$(CC) $(TFLAGS) -o $@ test_controls.c ../../src/pspurp_controls.c
	g++ -x c++ -fsyntax-only -Wall ../../src/pspurp_controls.c   # the fake08 copy compiles as C++
test_ctl_edit: test_ctl_edit.c ../../src/pspurp_ctl_edit.c ../../src/pspurp_ctl_edit.h ../../src/pspurp_controls.c
	$(CC) $(TFLAGS) -o $@ test_ctl_edit.c ../../src/pspurp_ctl_edit.c ../../src/pspurp_controls.c
	$(CC) -std=gnu99 -Os -Wall -Wextra -Wno-unused-parameter -fno-builtin -nostdlib -c -o /dev/null ../../src/pspurp_ctl_edit.c   # no libc
clean:
	rm -f test_controls test_ctl_edit
.PHONY: test clean
