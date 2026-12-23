#!/bin/sh
# Run on webOS. Writes only status replies to stdout, one JSON object per line.
set -eu
count=${1:-60}
case "$count" in ''|*[!0-9]*|?????*) echo "Choose 1 through 1800 samples" >&2; exit 2;; esac
if [ "$count" -lt 1 ] || [ "$count" -gt 1800 ]; then
    echo "Choose 1 through 1800 samples" >&2
    exit 2
fi
while [ "$count" -gt 0 ]; do
    luna-send -n 1 luna://org.webosbrew.piccap.service/status '{}' </dev/null 2>&1
    count=$((count-1))
    if [ "$count" -gt 0 ]; then sleep 1; fi
done
