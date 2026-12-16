#!/usr/bin/env bash
# Regenerates src/recomp/gen from game/default.xbe. Logs go to logs/.
cd "$(dirname "$0")" && exec toolchain/llvm-mingw/python/bin/python.exe tools/setup.py regen
