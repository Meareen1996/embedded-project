#!/bin/sh
# Manual service lifecycle; no changes to system boot configuration.
set -eu
cd "$(dirname "$0")"
directory="$(pwd)"
pidfile="$directory/service.pid"
is_running() {
    [ -r "$pidfile" ] || return 1
    service_pid="$(cat "$pidfile")"
    case "$service_pid" in ''|*[!0-9]*) return 1 ;; esac
    [ "$(readlink "/proc/$service_pid/exe" 2>/dev/null || true)" = "$directory/collector" ]
}
case "${1:-status}" in
    start)
        if is_running; then echo "C collector already running."; exit 0; fi
        [ -x "$directory/collector" ] || { echo "Missing collector executable" >&2; exit 1; }
        start-stop-daemon -S -b -m -p "$pidfile" -x /bin/sh -- "$directory/service.sh" run
        # The wrapper execs collector; allow startup and detect bind/config errors.
        attempt=0
        while [ "$attempt" -lt 3 ]; do
            sleep 1
            if is_running; then echo "C collector started."; exit 0; fi
            attempt=$((attempt + 1))
        done
        echo "C collector failed; inspect $directory/collector.log" >&2
        exit 1
        ;;
    run)
        exec "$directory/collector" "${DHT11_PORT:-/dev/ttyACM0}" 8088 >> "$directory/collector.log" 2>&1
        ;;
    stop)
        if is_running; then
            kill -TERM "$service_pid"
            attempt=0
            while is_running && [ "$attempt" -lt 3 ]; do sleep 1; attempt=$((attempt + 1)); done
            if is_running; then echo "C collector has not stopped" >&2; exit 1; fi
        fi
        rm -f "$pidfile"
        ;;
    status)
        if is_running; then echo "C collector running: $service_pid"; else echo "C collector stopped"; exit 1; fi
        ;;
    *) echo "Usage: $0 start|stop|status" >&2; exit 2 ;;
esac
