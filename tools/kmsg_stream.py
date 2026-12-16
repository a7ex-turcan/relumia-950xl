"""Stream the phone's kernel log to a file on the PC, so the last messages before a crash
survive it (RAM does not survive a reset on this phone, and there is no netconsole).

On the phone (one connection at a time, re-armed after each):
    setsid sh -c 'while true; do cat /dev/kmsg | nc -l -p 5555; done' < /dev/null > /dev/null 2>&1 &
On the PC:
    python tools/kmsg_stream.py out/kmsg-stream.log [host] [port]

The PC connects out to the phone (no listener on the PC, so no firewall prompt), appends
every line with the PC's time in front, and reconnects after a drop, e.g. after a reboot,
with a marker line. Each connection starts with the phone's whole log buffer again.
Ctrl+C or kill to stop.
"""
import socket
import sys
import time


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "out/kmsg-stream.log"
    host = sys.argv[2] if len(sys.argv) > 2 else "172.16.43.1"
    port = int(sys.argv[3]) if len(sys.argv) > 3 else 5555
    with open(out, "a", encoding="utf-8", errors="replace", buffering=1) as f:
        def mark(msg):
            f.write(f"{time.strftime('%H:%M:%S')} ==== {msg}\n")

        while True:
            try:
                s = socket.create_connection((host, port), timeout=5)
            except OSError:
                time.sleep(2)
                continue
            mark(f"connected to {host}:{port}")
            s.settimeout(None)
            buf = b""
            try:
                while True:
                    d = s.recv(65536)
                    if not d:
                        break
                    buf += d
                    *lines, buf = buf.split(b"\n")
                    now = time.strftime("%H:%M:%S")
                    for ln in lines:
                        f.write(f"{now} {ln.decode('utf-8', 'replace')}\n")
            except OSError as e:
                mark(f"connection error: {e}")
            finally:
                s.close()
            if buf:
                f.write(f"{time.strftime('%H:%M:%S')} {buf.decode('utf-8', 'replace')}\n")
            mark("disconnected")
            time.sleep(2)


if __name__ == "__main__":
    main()
