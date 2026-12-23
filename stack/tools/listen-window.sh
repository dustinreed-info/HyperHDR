#!/bin/sh
# Optional webOS test. Run locally with sh. No timers or startup jobs persist.
# Keep this shell open. A forced kill or power loss can prevent automatic restore.
set -eu
api=luna://com.webos.service.wifi/p2p
read_listener() {
    luna-send -n 1 "$api/getstate" '{}' </dev/null 2>&1
}
matches() {
    printf '%s\n' "$1" | grep -Eq '"'"$2"'"[[:space:]]*:[[:space:]]*"'"$3"'"'
}
change_listener() {
    reply=$(luna-send -n 1 "$api/setstate" "{\"listenState\":\"$1\"}" </dev/null 2>&1) || return 1
    printf '%s\n' "$reply" | grep -Eq '"returnValue"[[:space:]]*:[[:space:]]*true' || return 1
    matches "$(read_listener)" listenState "$1"
}
case "${1:-status}" in
    status) read_listener; exit 0 ;;
    restore) change_listener enabled && echo 'Discovery enabled.' || exit 1; exit 0 ;;
    ''|*[!0-9]*|?????*) echo 'Choose status, restore or 1 to 1800 seconds.' >&2; exit 2 ;;
esac
if [ "$1" -lt 1 ] || [ "$1" -gt 1800 ]; then exit 2; fi
initial=$(read_listener)
if ! matches "$initial" P2P enabled || ! matches "$initial" listenState enabled; then
    echo 'Wi-Fi Direct listening is already off or unavailable. No change.' >&2
    exit 1
fi
if ! luna-send -n 1 luna://com.webos.service.connectionmanager/getStatus '{}' </dev/null 2>&1 |
    grep -Eq '"wifiDirect"[[:space:]]*:[[:space:]]*\{[[:space:]]*"state"[[:space:]]*:[[:space:]]*"disconnected"[[:space:]]*\}'; then
    echo 'An idle Wi-Fi Direct connection could not be verified. No change.' >&2
    exit 1
fi
restore_listener() {
    trap - EXIT HUP INT TERM
    if change_listener enabled; then echo 'Discovery restored.'
    else echo 'Restore failed. Check Wi-Fi Direct or run sh listen-window.sh restore.' >&2; exit 1; fi
}
trap restore_listener EXIT
trap 'exit 1' HUP INT TERM
change_listener disabled
echo "Wi-Fi Direct discovery paused for $1 seconds."
sleep "$1"
