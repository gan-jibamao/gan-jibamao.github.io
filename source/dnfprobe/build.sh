#!/bin/sh
# DNFProbe 构建 — iSH (Alpine aarch64), clang + lld, 无 SDK
set -e
cd "$(dirname "$0")"
CC=${CC:-clang}
TARGET=arm64-apple-ios15.0

echo "[1/3] compile"
$CC -target $TARGET -c -O2 -fno-builtin -fno-stack-protector -o DNFProbe.o DNFProbe.c

echo "[2/3] link dylib"
$CC -target $TARGET -dynamiclib -nostdlib -undefined dynamic_lookup \
    -fuse-ld=lld -fno-stack-protector -O2 -Wl,-adhoc_codesign \
    -o DNFProbe.dylib DNFProbe.o

echo "[3/3] strip"
llvm-strip -s DNFProbe.dylib 2>/dev/null || true

ls -l DNFProbe.dylib
