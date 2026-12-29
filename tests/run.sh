#!/bin/bash
# Host tests (run on the build host: gcc). Usage: tests/run.sh
set -e
cd "$(dirname "$0")/.."
gcc -std=gnu99 -Wall -Wno-unused -g -fsanitize=address,undefined -o tests/test_library tests/test_library.c src/library.c src/json.c src/syncsum.c
./tests/test_library
gcc -std=gnu99 -Wall -Wno-unused -g -fsanitize=address,undefined -o tests/test_device tests/test_device.c src/device_info.c src/json.c
./tests/test_device
gcc -std=gnu99 -Wall -Wno-unused -g -fsanitize=address,undefined -DPSPURP_FLIP_HOST -o tests/test_flip tests/test_flip.c src/pspurp_flip.c
./tests/test_flip
gcc -std=gnu99 -Wall -Wno-unused -g -fsanitize=address,undefined -Itests/journal_stub -o tests/test_journal tests/test_journal.c
./tests/test_journal
gcc -std=gnu99 -Wall -Wno-unused -g -fsanitize=address,undefined -Itests/journal_stub -o tests/test_home tests/test_home.c
./tests/test_home
gcc -std=gnu99 -Wall -Wno-unused -Wno-format-truncation -g -fsanitize=address,undefined -o tests/test_pending tests/test_pending.c
./tests/test_pending | grep -v '^  log:'
make -s -C tests/controls
gcc -std=gnu99 -Wall -Wno-unused -g -fsanitize=address,undefined -Itests/remote_stub -o tests/test_remote tests/test_remote.c
./tests/test_remote
gcc -std=gnu99 -Wall -Wno-unused -g -fsanitize=address,undefined -o tests/test_awake tests/test_awake.c
./tests/test_awake
gcc -std=gnu99 -Wall -Wno-unused -g -fsanitize=address,undefined -o tests/test_usb_watch tests/test_usb_watch.c
./tests/test_usb_watch
gcc -std=gnu99 -Wall -Wno-unused -Wno-format-truncation -g -fsanitize=address,undefined -Itests/usb_stub -o tests/test_usb tests/test_usb.c
./tests/test_usb
