#!/bin/sh
set -eu
cd "$(dirname "$0")"
if [ -f run.pid ] && kill -0 "$(cat run.pid)" 2>/dev/null; then
    echo "Dashboard already running."
    exit 1
fi
echo $$ > run.pid
backend=''
viewer=''
previous_ui="$(pidof mxapp2 2>/dev/null || true)"
cleanup() {
    if [ -n "$viewer" ]; then kill "$viewer" 2>/dev/null || true; wait "$viewer" 2>/dev/null || true; fi
    if [ -n "$backend" ]; then kill "$backend" 2>/dev/null || true; wait "$backend" 2>/dev/null || true; fi
    for pid in $previous_ui; do kill -CONT "$pid" 2>/dev/null || true; done
    rm -f run.pid
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
# 暂停原厂界面，防止它的时钟反复覆盖 framebuffer；退出时恢复。
for pid in $previous_ui; do kill -STOP "$pid" 2>/dev/null || true; done
case "${DHT11_BACKEND:-c}" in
    c)
        # 后台服务独立运行；关闭/重启界面不会停止串口采集。
        /bin/sh ../dht11-receiver/service.sh start
        ;;
    python)
        # 保留原演示，切换前先停止C服务，避免同时占用串口和8088端口。
        python3 collector.py --serial "${DHT11_PORT:-/dev/ttyACM0}" > collector.log 2>&1 &
        backend=$!
        ;;
    *) echo "Unknown DHT11_BACKEND" >&2; exit 1 ;;
esac
QT_QPA_PLATFORM=linuxfb QT_QUICK_BACKEND=software QT_QPA_EVDEV_TOUCHSCREEN_PARAMETERS=/dev/input/event1 \
    /usr/bin/qmlscene main.qml > qt.log 2>&1 &
viewer=$!
wait "$viewer"
