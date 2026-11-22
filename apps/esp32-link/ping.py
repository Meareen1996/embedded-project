#!/usr/bin/env python3
"""Linux UART smoke test, using only Python's standard library."""
import fcntl
import os
import select
import struct
import sys
import termios
import time


def exchange(fd, command, expected, timeout=3):
    termios.tcflush(fd, termios.TCIFLUSH)
    written = os.write(fd, command + b"\n")
    if written != len(command) + 1:
        raise RuntimeError("Short serial write")
    pending = b""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        ready, _, _ = select.select([fd], [], [], max(0, deadline - time.monotonic()))
        if not ready:
            break
        data = os.read(fd, 256)
        if not data:
            raise RuntimeError("Serial device disconnected")
        pending += data
        while b"\n" in pending:
            line, pending = pending.split(b"\n", 1)
            if line.rstrip(b"\r") == expected:
                return
        if len(pending) > 256:
            raise RuntimeError("Serial response too long")
    raise RuntimeError("No matching reply: {!r}".format(pending))


def check(port):
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    saved = termios.tcgetattr(fd)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        settings = termios.tcgetattr(fd)
        settings[0] = settings[1] = settings[3] = 0
        settings[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        settings[4] = settings[5] = termios.B115200
        settings[6][termios.VMIN] = settings[6][termios.VTIME] = 0
        termios.tcsetattr(fd, termios.TCSANOW, settings)
        fcntl.ioctl(fd, termios.TIOCMBIC, struct.pack("I", termios.TIOCM_DTR | termios.TIOCM_RTS))
        # 打开串口可能触发自动复位，给固件完成启动的时间。
        time.sleep(1)
        for attempt in range(1, 4):
            exchange(fd, b"PING", b"PONG")
            print("{}: PING -> PONG".format(attempt), flush=True)
        exchange(fd, b"BAD", b"ERR")
        exchange(fd, b"X" * 20, b"ERR")
        exchange(fd, b"PING", b"PONG")
        print("PASS: bidirectional serial link; invalid/long commands rejected; parser recovered.")
    finally:
        termios.tcsetattr(fd, termios.TCSANOW, saved)
        os.close(fd)


if __name__ == "__main__":
    try:
        check(sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0")
    except (OSError, RuntimeError) as error:
        sys.exit("FAIL: {}".format(error))
