#!/bin/bash
# Run on Mac; keep forwarding local to this computer.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BOARD=100ask_IMX6ULL
CLI=/Applications/wechatwebdevtools.app/Contents/MacOS/cli
adb -s "$BOARD" get-state >/dev/null
FORWARDS="$(adb forward --list)"
if ! echo "$FORWARDS" | awk -v board="$BOARD" '$1 == board && $2 == "tcp:18088" && $3 == "tcp:8088" { found=1 } END { exit !found }'; then
    adb -s "$BOARD" forward --no-rebind tcp:18088 tcp:8088
fi
curl -fsS --max-time 3 http://127.0.0.1:18088/data
echo
"$CLI" open --project "$ROOT/apps/wechat-dht11" --lang zh
