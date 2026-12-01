#!/bin/bash
# Host tests (run on moonfall: gcc). Usage: tests/run.sh
set -e
cd "$(dirname "$0")/.."
gcc -std=gnu99 -Wall -Wno-unused -g -fsanitize=address,undefined -o tests/test_library tests/test_library.c src/library.c src/json.c src/syncsum.c
./tests/test_library
gcc -std=gnu99 -Wall -Wno-unused -g -fsanitize=address,undefined -o tests/test_device tests/test_device.c src/device_info.c src/json.c
./tests/test_device
