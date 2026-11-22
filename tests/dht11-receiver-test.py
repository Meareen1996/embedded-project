"""Run on Linux: exercise the actual C receiver through a pseudo-terminal."""
import json
import os
import pathlib
import pty
import select
import signal
import subprocess
import termios
import time

binary = pathlib.Path(__file__).resolve().parents[1] / "build/dht11-receiver/receiver-host"


def frame(seq, ok=True):
    data = dict(type="dht11", seq=seq, uptime_ms=seq * 2000, ok=ok)
    data.update(dict(temperature_c=24.9, humidity_pct=49.0) if ok else dict(error="DHT_READ_FAILED"))
    return json.dumps(data, separators=(",", ":")).encode() + b"\n"


master, slave = pty.openpty()
before = termios.tcgetattr(slave)
proc = subprocess.Popen([str(binary), os.ttyname(slave)], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
try:
    assert select.select([proc.stderr], [], [], 3)[0], "startup timeout"
    assert b"Listening" in proc.stderr.readline()
    competitor = subprocess.run([str(binary), os.ttyname(slave)], capture_output=True, timeout=3)
    assert competitor.returncode == 1 and b"lock/get" in competitor.stderr
    first = frame(1)
    os.write(master, first[:17])
    time.sleep(0.05)
    os.write(master, first[17:] + frame(2, False) + frame(3).replace(b"\n", b"\r\n"))
    os.write(master, b'not-json\n' + frame(8).replace(b'24.9', b'99.9') +
             frame(8).replace(b'24.9', b'1e999') + frame(8).replace(b'24.9', b'NaN') +
             frame(8).replace(b'"seq":8', b'"seq":4294967296') + frame(8)[:-1] + b'junk\n')
    os.write(master, b'x' * 700 + b'\n' + frame(4))
    os.write(master, frame(8)[:-1] + b'\0hidden\n' + frame(5))
    output = b""
    deadline = time.monotonic() + 3
    while output.count(b"\n") < 5 and time.monotonic() < deadline:
        if select.select([proc.stdout], [], [], 0.1)[0]:
            output += os.read(proc.stdout.fileno(), 4096)
    proc.send_signal(signal.SIGTERM)
    tail, errors = proc.communicate(timeout=3)
    output += tail
    lines = output.decode().splitlines()
    assert proc.returncode == 0 and len(lines) == 5, (output, errors)
    assert [line.split()[0] for line in lines] == [f"seq={i}" for i in range(1, 6)]
    assert "sensor_error=DHT_READ_FAILED" in lines[1]
    assert all("temperature=24.9 C humidity=49.0 %" in lines[i] for i in (0, 2, 3, 4))
    assert termios.tcgetattr(slave) == before, "serial settings not restored"
finally:
    if proc.poll() is None:
        proc.kill()
        proc.wait()
    os.close(master)
    os.close(slave)

master, slave = pty.openpty()
proc = subprocess.Popen([str(binary), os.ttyname(slave)], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
try:
    assert select.select([proc.stderr], [], [], 3)[0]
    assert b"Listening" in proc.stderr.readline()
    os.close(master)
    master = None
    output, errors = proc.communicate(timeout=3)
    assert proc.returncode == 1 and b"disconnected" in errors
finally:
    if proc.poll() is None:
        proc.kill()
        proc.wait()
    if master is not None:
        os.close(master)
    os.close(slave)

print("PASS: fragmented/combined frames, errors, validation, overflow/NUL recovery, locking, shutdown and disconnect")
