#!/usr/bin/env bash
# Development build of build/vexx.exe; players use the launcher.
set -euo pipefail
cd "$(dirname "$0")"
# Our changes to the toolkit, once per fresh clone.
git -C xboxrecomp diff --quiet && git -C xboxrecomp apply ../patches/xboxrecomp.patch
toolchain/llvm-mingw/python/bin/python.exe tools/setup.py build
