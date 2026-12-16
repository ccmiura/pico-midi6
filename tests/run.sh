#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tiny="${PICO_SDK_PATH:-$HOME/pico-sdk}/lib/tinyusb/src"
mkdir -p build
cc -std=c11 -O2 -Wall -Wextra -Werror -I. -isystem "$tiny" \
    tests/router.c usb_descriptors.c "$tiny/class/midi/midi_device.c" \
    "$tiny/common/tusb_fifo.c" -o build/router-test
build/router-test
python3 tests/check_image.py
