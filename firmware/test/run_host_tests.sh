#!/bin/zsh
# 在 Mac 上跑纯逻辑测试
set -e
ROOT=${0:A:h:h}
mkdir -p "$ROOT/test/build"
clang++ -std=c++17 -Wall -Wextra -I"$ROOT/zz_stick/src" "$ROOT/test/test_core.cpp" -o "$ROOT/test/build/test_core"
"$ROOT/test/build/test_core"
