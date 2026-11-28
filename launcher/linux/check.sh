#!/bin/sh
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ "$#" -eq 0 ]; then
    exec python3 -B "$base/test_launcher.py"
fi
log=$1
set +e
python3 -B "$base/test_launcher.py" > "$log" 2>&1
result=$?
printf '%s\n' "$result" > "$log.exit"
cat "$log"
exit "$result"
