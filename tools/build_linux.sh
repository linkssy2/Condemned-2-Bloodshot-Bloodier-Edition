#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
if [[ $(uname -s) != Linux || $(uname -m) != x86_64 ]]; then
    printf '%s\n' 'Native Linux builds require Linux x86-64.' >&2
    exit 1
fi
build="${C2_BUILD_DIR:-$root/out/build/linux-native}"
cmake -S "$root/linux" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER="${CC:-clang-22}" -DCMAKE_CXX_COMPILER="${CXX:-clang++-22}"
cmake --build "$build" --parallel "${JOBS:-4}" "$@"
