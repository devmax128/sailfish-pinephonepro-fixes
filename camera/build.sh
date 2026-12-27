#!/bin/sh
# Cross-builds the two helpers into camera/bin/ (Debian/Ubuntu: gcc-aarch64-linux-gnu libc6-dev-arm64-cross)
set -e
cd "$(dirname "$0")"; mkdir -p bin
CC=${CC:-aarch64-linux-gnu-gcc}
$CC -O2 -Wall -static -s -o bin/rkisp1-3a src/rkisp1-3a.c -lm
# no libc dependency, so it loads on the older glibc of Sailfish OS
$CC -O2 -Wall -fPIC -shared -nostdlib -fno-stack-protector -fno-builtin -s -o bin/ready-shim.so src/ready-shim.c
