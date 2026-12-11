#!/bin/sh
# Headless own-disc setup and play. Keep the game in the launcher's process tree.
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
export RECOMPLAUNCHER=1
export C2_ORIGINAL_LD_LIBRARY_PATH="${LD_LIBRARY_PATH-}"
export LD_LIBRARY_PATH="$base/payload/python/lib:$base/lib"
export PYTHONHOME="$base/payload/python" PYTHONNOUSERSITE=1
unset PYTHONPATH
exec "$base/payload/python/bin/python3" -B "$base/payload/setup_backend.py" --root "$base" --recomplauncher "$@"
