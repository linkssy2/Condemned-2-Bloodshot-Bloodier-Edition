#!/bin/sh
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
stage="$base/launcher/update"
if [ -e "$stage/transaction.json" ] || [ -L "$stage/transaction.json" ]; then
    runner="$stage/runner"
    for path in "$base/launcher" "$stage" "$stage/transaction.json" "$runner" "$runner/lib" \
        "$runner/python" "$runner/python/bin" "$runner/python/lib" "$runner/python/bin/python3" "$runner/release_install.py"; do
        if [ -L "$path" ]; then
            printf '%s\n' 'The update recovery folder is redirected. Restore the complete package before continuing.' >&2
            exit 1
        fi
    done
    if [ ! -f "$stage/transaction.json" ] || [ ! -x "$runner/python/bin/python3" ] || [ ! -f "$runner/release_install.py" ]; then
        printf '%s\n' 'Update recovery files are missing. Restore the complete package before continuing.' >&2
        exit 1
    fi
    export C2_ORIGINAL_LD_LIBRARY_PATH="${C2_ORIGINAL_LD_LIBRARY_PATH-${LD_LIBRARY_PATH-}}"
    export PYTHONHOME="$runner/python" PYTHONNOUSERSITE=1
    export LD_LIBRARY_PATH="$runner/lib:$runner/python/lib"
    unset PYTHONPATH LD_PRELOAD
    exec "$runner/python/bin/python3" -B "$runner/release_install.py" --root "$base" recover --restart
fi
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
