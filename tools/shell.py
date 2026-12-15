#!/usr/bin/env python3
"""Open an interactive shell or run a single command on the Lumia 950 XL over USB RNDIS (telnet 172.16.43.1:23).

Usage:
    .venv/Scripts/python tools/shell.py                   # interactive shell
    .venv/Scripts/python tools/shell.py "uname -a"        # run one command and print stdout
    .venv/Scripts/python tools/shell.py -t 120 "cmd"      # same, waiting up to 120 s for it to end
"""
import re
import socket
import sys
import threading
import time

HOST = "172.16.43.1"
PORT = 23

IAC = 255
DONT, DO, WONT, WILL, SB, SE = 254, 253, 252, 251, 250, 240


def strip_telnet(data: bytes, sock: socket.socket) -> bytes:
    """Filter out Telnet IAC negotiation bytes and refuse options cleanly."""
    out = bytearray()
    i = 0
    n = len(data)
    while i < n:
        if data[i] == IAC and i + 1 < n:
            cmd = data[i + 1]
            if cmd == IAC:
                out.append(IAC)
                i += 2
            elif cmd in (DO, DONT, WILL, WONT) and i + 2 < n:
                opt = data[i + 2]
                if cmd == DO:
                    sock.sendall(bytes([IAC, WONT, opt]))
                elif cmd == WILL:
                    sock.sendall(bytes([IAC, DONT, opt]))
                i += 3
            elif cmd == SB:
                j = i + 2
                while j + 1 < n and not (data[j] == IAC and data[j + 1] == SE):
                    j += 1
                i = j + 2
            else:
                i += 2
        else:
            out.append(data[i])
            i += 1
    return bytes(out)


def run_command(cmd: str, host: str = HOST, port: int = PORT, timeout: float = 15.0) -> str:
    s = socket.create_connection((host, port), timeout=timeout)
    s.settimeout(0.5)
    marker_start = "__RELUMIA950XL_START__"
    marker_end = "__RELUMIA950XL_END__"

    payload = f"echo {marker_start}; ({cmd}) 2>&1; echo {marker_end}; exit\n".encode("utf-8")
    s.sendall(payload)
    # The shell echoes the command line, which contains the end marker too: only
    # the marker alone on its own line means the command has finished.
    end_line = re.compile(rb"(?:^|\n)" + marker_end.encode() + rb"\r?(?:\n|$)")

    out = bytearray()
    t1 = time.time()
    while time.time() - t1 < timeout:
        try:
            chunk = s.recv(65536)
            if not chunk:
                break
            out.extend(strip_telnet(chunk, s))
            if end_line.search(out):
                break
        except socket.timeout:
            if end_line.search(out):
                break
    s.close()

    text = out.decode("utf-8", errors="replace").replace("\r\n", "\n").replace("\r", "")
    lines = text.splitlines()
    started = False
    result = []
    for line in lines:
        if line.strip() == marker_start:
            started = True
            continue
        if started:
            if line.strip() == marker_end:
                break
            result.append(line)
    return "\n".join(result)


def interactive(host: str = HOST, port: int = PORT):
    s = socket.create_connection((host, port), timeout=5.0)
    stop = threading.Event()

    def reader():
        while not stop.is_set():
            try:
                data = s.recv(4096)
                if not data:
                    stop.set()
                    break
                clean = strip_telnet(data, s)
                if clean:
                    sys.stdout.buffer.write(clean)
                    sys.stdout.buffer.flush()
            except OSError:
                stop.set()
                break

    t = threading.Thread(target=reader, daemon=True)
    t.start()
    try:
        while not stop.is_set():
            line = sys.stdin.readline()
            if not line:
                break
            s.sendall(line.encode("utf-8"))
    except KeyboardInterrupt:
        pass
    finally:
        stop.set()
        s.close()


if __name__ == "__main__":
    args = sys.argv[1:]
    timeout = 15.0
    if len(args) >= 2 and args[0] in ("-t", "--timeout"):
        timeout = float(args[1])
        args = args[2:]
    if args:
        print(run_command(" ".join(args), timeout=timeout))
    else:
        interactive()
