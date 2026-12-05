#!/bin/sh
# 编译脚本 —— 需要 clang + lld（iSH / Alpine Linux aarch64 已验证）
set -e

CC=${CC:-clang}
TARGET=arm64-apple-ios15.0

echo "[1/4] 编译主 dylib 目标文件"
$CC -target $TARGET -c -O2 -fno-builtin -fno-stack-protector -o DankeProbe.o DankeProbe.c

echo "[2/4] 编译 UI 目标文件"
$CC -x objective-c -target $TARGET -c -fobjc-runtime=ios-15.0 -fblocks -O2 \
    -fno-stack-protector -I. -o DankeUI.o DankeUI.m

echo "[3/4] 链接成单个 dylib"
$CC -target $TARGET -dynamiclib -nostdlib -undefined dynamic_lookup \
    -fuse-ld=lld -fno-stack-protector -O2 -Wl,-adhoc_codesign \
    -o DankeProbe.dylib DankeProbe.o DankeUI.o

echo "[4/4] strip 符号表"
llvm-strip -s DankeProbe.dylib || echo "警告：strip 失败，继续"

echo "完成: DankeProbe.dylib ($(ls -l DankeProbe.dylib | awk '{print $5}') 字节)"
