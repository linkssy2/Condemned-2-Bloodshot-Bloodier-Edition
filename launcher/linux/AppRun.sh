#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
exec "$here/payload/python/bin/python3" -I -S -B "$here/linux/appimage.py" "$@"
