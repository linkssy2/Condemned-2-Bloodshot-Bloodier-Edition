#!/bin/sh
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ -x "$base/payload/python/bin/python3" ]; then
    export C2_ORIGINAL_LD_LIBRARY_PATH="${LD_LIBRARY_PATH-}"
    export LD_LIBRARY_PATH="$base/payload/gtk/lib:$base/payload/python/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    export PYTHONHOME="$base/payload/python"
    export PYTHONPATH="$base/payload/python/lib/python3.10/site-packages"
    export PYTHONNOUSERSITE=1
    exec "$base/payload/python/bin/python3" -B "$base/linux/bootstrap.py" --root "$base" "$@"
fi
if ! command -v python3 >/dev/null 2>&1; then
    printf '%s\n' 'The native launcher requires Python 3 with PyGObject and GTK 3.' >&2
    exit 1
fi
exec python3 -B "$base/linux/launcher.py" --root "$base" "$@"
