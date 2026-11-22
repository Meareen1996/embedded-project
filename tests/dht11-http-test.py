"""Exercise the actual modular C service over a Linux PTY and loopback HTTP."""
import concurrent.futures
import http.client
import json
import os
from pathlib import Path
import pty
import signal
import socket
import subprocess
import tempfile
import termios
import time

binary = Path(__file__).resolve().parents[1] / "build/dht11-receiver/collector-host"
with socket.socket() as reservation:
    reservation.bind(("127.0.0.1", 0))
    port = reservation.getsockname()[1]


def get(path="/data", method="GET"):
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=2)
    try:
        connection.request(method, path)
        response = connection.getresponse()
        status, headers = response.status, dict(response.getheaders())
        body = response.read()
        return status, headers, json.loads(body) if status == 200 else body
    finally:
        connection.close()


def wait_for(predicate, timeout=4):
    deadline = time.monotonic() + timeout
    latest = None
    while time.monotonic() < deadline:
        try:
            latest = get()[2]
            if predicate(latest):
                return latest
        except (OSError, http.client.HTTPException):
            pass
        time.sleep(0.05)
    raise AssertionError(latest)


def frame(seq, ok=True):
    data = dict(type="dht11", seq=seq, uptime_ms=seq * 2000, ok=ok)
    data.update(dict(temperature_c=24.9, humidity_pct=49.0) if ok else dict(error="DHT_READ_FAILED"))
    return json.dumps(data, separators=(",", ":")).encode() + b"\n"


master, slave = pty.openpty()
original = termios.tcgetattr(slave)
with tempfile.TemporaryDirectory() as directory, tempfile.TemporaryFile() as log:
    link = Path(directory) / "serial"
    link.symlink_to(os.ttyname(slave))
    process = subprocess.Popen([str(binary), str(link), str(port)], stdout=log, stderr=log)
    second_master = second_slave = None
    try:
        state = wait_for(lambda s: s["state"] == "waiting")
        assert state["temperature_c"] is None and state["good"] == 0
        # An incomplete HTTP client must not hold up serial reception or other clients.
        slow = socket.create_connection(("127.0.0.1", port))
        slow.sendall(b"GET /data HTTP/1.1\r\nHost: localhost\r\n")
        os.write(master, frame(1)[:17])
        assert get()[2]["state"] == "waiting"
        os.write(master, frame(1)[17:])
        state = wait_for(lambda s: s["seq"] == 1)
        assert state["state"] == "ok" and state["temperature_c"] == 24.9 and state["good"] == 1
        os.write(master, frame(1))
        time.sleep(0.1)
        assert get()[2]["good"] == 1
        invalid = (b"not-json\n" + frame(9).replace(b"24.9", b"NaN") +
                   frame(9).replace(b"24.9", b"99.9") + frame(9).replace(b"24.9", b"1e999") +
                   frame(9).replace(b'"seq":9', b'"seq":4294967296') + frame(9)[:-1] + b"junk\n")
        os.write(master, invalid + frame(2).replace(b"\n", b"\r\n"))
        assert wait_for(lambda s: s["seq"] == 2)["good"] == 2
        os.write(master, b"x" * 700 + b"\n" + frame(9)[:-1] + b"\0hidden\n" + frame(3))
        assert wait_for(lambda s: s["seq"] == 3)["good"] == 3
        os.write(master, frame(4, False))
        state = wait_for(lambda s: s["seq"] == 4)
        assert state["state"] == "sensor_error" and state["bad"] == 1 and state["humidity_pct"] is None
        os.write(master, frame(5) + frame(6))
        assert wait_for(lambda s: s["seq"] == 6)["good"] == 5
        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
            results = list(pool.map(lambda _: get(), range(24)))
        assert all(status == 200 and body["seq"] == 6 for status, _, body in results)
        headers = results[0][1]
        assert headers["Cache-Control"] == "no-store" and headers["Content-Type"].startswith("application/json")
        assert get("/missing")[0] == 404 and get(method="POST")[0] != 200
        slow.close()
        state = wait_for(lambda s: s["state"] == "stale", timeout=8)
        assert state["temperature_c"] is None and state["humidity_pct"] is None
        os.close(master)
        master = None
        state = wait_for(lambda s: s["state"] == "offline")
        assert state["seq"] is None and state["temperature_c"] is None
        second_master, second_slave = pty.openpty()
        second_original = termios.tcgetattr(second_slave)
        link.unlink()
        link.symlink_to(os.ttyname(second_slave))
        wait_for(lambda s: s["state"] == "waiting")
        # A freshly rebooted MCU may restart its sequence at 1.
        os.write(second_master, frame(1))
        state = wait_for(lambda s: s["state"] == "ok")
        assert state["seq"] == 1 and state["good"] == 6
        process.send_signal(signal.SIGTERM)
        assert process.wait(timeout=3) == 0
        assert termios.tcgetattr(second_slave) == second_original
    except BaseException:
        log.seek(0)
        print(log.read().decode(errors="replace"))
        raise
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        if master is not None:
            os.close(master)
        os.close(slave)
        if second_master is not None:
            os.close(second_master)
            os.close(second_slave)

print("PASS: real C HTTP service, serial framing/validation, duplicate rejection, concurrent clients, stale/error/offline/reconnect and clean shutdown")
