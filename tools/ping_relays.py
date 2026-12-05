#!/usr/bin/env python3
"""Pings every room server in data/relays.tsv and says whether each one answers.

Exits with an error if any server stays quiet, which is how the scheduled check on GitHub raises the alarm.
Run it by hand from the repo root: python3 tools/ping_relays.py

The "relay build" in each answer says which version of the relay program that server is running.
"""
import socket
import sys
import time


def ping(ip: str, port: int) -> str:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(3)
    try:
        for _ in range(4):
            started = time.time()
            sock.sendto(b"WM2R|PING|check".ljust(64), (ip, port))
            try:
                data, _ = sock.recvfrom(2048)
            except socket.timeout:
                continue
            text = data.decode("ascii", "replace").strip()
            parts = text.split("|")
            if len(parts) >= 5 and parts[1] == "PONG":
                build = parts[5] if len(parts) > 5 else "1"
                return f"up, {parts[3]} of {parts[4]} rooms in use, relay build {build}, {(time.time() - started) * 1000:.0f} ms"
        return ""
    finally:
        sock.close()


def main() -> int:
    failed = 0
    for line in open("data/relays.tsv", encoding="utf-8"):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        cols = line.split("\t")
        if len(cols) < 3:
            continue
        name, ip, port = cols[0], cols[1], int(cols[2])
        answer = ping(ip, port)
        if answer:
            print(f"{name} ({ip}:{port}): {answer}")
        else:
            print(f"{name} ({ip}:{port}): NO ANSWER")
            failed += 1
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
