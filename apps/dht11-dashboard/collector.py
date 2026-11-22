#!/usr/bin/env python3
"""ESP32 serial -> validated current sample -> local Qt JSON endpoint."""
import argparse
import fcntl
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
import math
import os
from pathlib import Path
import select
import struct
import termios
import threading
import time


def reject_constant(value):
    raise ValueError("Non-finite JSON constant: " + value)


def usb_identity(port):
    device = (Path("/sys/class/tty") / Path(port).name / "device").resolve()
    for parent in (device, *device.parents):
        if (parent / "idVendor").exists() and (parent / "idProduct").exists():
            return ((parent / "idVendor").read_text().strip(),
                    (parent / "idProduct").read_text().strip())
    return None


class Readings:
    def __init__(self):
        self.lock = threading.Lock()
        self.connected = False
        self.wrong_port = False
        self.sample = None
        self.received_at = None
        self.good = self.bad = 0

    def connection(self, connected, wrong_port=False):
        with self.lock:
            self.connected = connected
            self.wrong_port = wrong_port
            if not connected:
                self.sample = self.received_at = None

    def ingest(self, line):
        try:
            frame = json.loads(line, parse_constant=reject_constant)
            if not isinstance(frame, dict) or frame.get("type") != "dht11":
                return False
            if type(frame.get("ok")) is not bool:
                return False
            if any(type(frame.get(key)) is not int or not 0 <= frame[key] <= 0xffffffff
                   for key in ("seq", "uptime_ms")):
                return False
            if frame["ok"]:
                for key, low, high in (("temperature_c", -40, 80), ("humidity_pct", 0, 100)):
                    value = frame.get(key)
                    if type(value) not in (int, float) or not low <= value <= high or not math.isfinite(value):
                        return False
        except (ValueError, TypeError, UnicodeError):
            return False
        with self.lock:
            if self.sample and (frame["seq"], frame["uptime_ms"]) == (self.sample["seq"], self.sample["uptime_ms"]):
                return False
            self.sample = frame
            self.received_at = time.monotonic()
            self.good += int(frame["ok"])
            self.bad += int(not frame["ok"])
        print(json.dumps(frame, allow_nan=False), flush=True)
        return True

    def snapshot(self):
        with self.lock:
            age = None if self.received_at is None else time.monotonic() - self.received_at
            if self.wrong_port:
                state = "wrong_port"
            elif not self.connected:
                state = "offline"
            elif self.sample is None:
                state = "waiting"
            elif age > 6:
                state = "stale"
            else:
                state = "ok" if self.sample["ok"] else "sensor_error"
            return {
                "state": state,
                "temperature_c": self.sample["temperature_c"] if state == "ok" else None,
                "humidity_pct": self.sample["humidity_pct"] if state == "ok" else None,
                "seq": self.sample["seq"] if self.sample else None,
                "sample_age_s": round(age, 1) if age is not None else None,
                "good": self.good, "bad": self.bad,
            }


def collect(port, readings, stop):
    while not stop.is_set():
        fd = None
        saved = None
        wrong_port = False
        try:
            # 相同 ttyACM0 名字可能是另一 USB-C 口，不能只按设备名判断通道。
            wrong_port = usb_identity(port) == ("303a", "1001")
            if wrong_port:
                readings.connection(False, wrong_port=True)
                stop.wait(1)
                continue
            fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            saved = termios.tcgetattr(fd)
            settings = termios.tcgetattr(fd)
            settings[0] = settings[1] = settings[3] = 0
            settings[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
            settings[4] = settings[5] = termios.B115200
            settings[6][termios.VMIN] = settings[6][termios.VTIME] = 0
            termios.tcsetattr(fd, termios.TCSANOW, settings)
            # USB 转串口的 DTR/RTS 连着自动下载电路；采集时保持不触发下载。
            fcntl.ioctl(fd, termios.TIOCMBIC, struct.pack("I", termios.TIOCM_DTR | termios.TIOCM_RTS))
            termios.tcflush(fd, termios.TCIFLUSH)
            readings.connection(True)
            pending = b""
            dropping = False
            while not stop.is_set():
                ready, _, _ = select.select([fd], [], [], 0.5)
                if not ready:
                    continue
                chunk = os.read(fd, 512)
                if not chunk:
                    raise OSError("Serial disconnected")
                if dropping:
                    if b"\n" not in chunk:
                        continue
                    chunk = chunk.split(b"\n", 1)[1]
                    dropping = False
                pending += chunk
                while b"\n" in pending:
                    line, pending = pending.split(b"\n", 1)
                    if len(line) <= 512:
                        if not readings.ingest(line) and line.strip():
                            print("DEVICE: " + line.decode("utf-8", errors="replace"), flush=True)
                if len(pending) > 512:
                    pending = b""
                    dropping = True
        except OSError as error:
            print("Serial: {}".format(error), flush=True)
        finally:
            readings.connection(False, wrong_port=wrong_port)
            if fd is not None:
                try:
                    if saved is not None:
                        termios.tcsetattr(fd, termios.TCSANOW, saved)
                except OSError:
                    pass
                os.close(fd)
        stop.wait(1)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--serial", default="/dev/ttyACM0")
    parser.add_argument("--port", type=int, default=8088)
    args = parser.parse_args()
    readings = Readings()
    stop = threading.Event()

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path != "/data":
                self.send_error(404)
                return
            body = json.dumps(readings.snapshot(), allow_nan=False).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *_args):
            pass

    server = HTTPServer(("127.0.0.1", args.port), Handler)
    worker = threading.Thread(target=collect, args=(args.serial, readings, stop), daemon=True)
    worker.start()
    print("DHT11 collector listening on 127.0.0.1:{}".format(args.port), flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        stop.set()
        worker.join(2)
        server.server_close()


if __name__ == "__main__":
    main()
