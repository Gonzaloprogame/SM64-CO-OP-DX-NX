#!/usr/bin/env python3
"""PC-side peer for nettest.nro (see nettest.c).

    python3 port/tests/net/peer.py <switch-ip>      (real console on the LAN)
    python3 port/tests/net/peer.py 127.0.0.1        (emulator on this machine)

Role 1: client of the Switch's host test (UDP 7777): ping1 -> pong1, ping2 -> pong2, done.
Role 2: server for the Switch's join tests (UDP 7778): answers each 'modlist' with 'welcome'.
Exit code 0 when every exchange completed.
"""
import socket
import sys
import time

switch_ip = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
joins_expected = int(sys.argv[2]) if len(sys.argv) > 2 else 2
deadline = time.time() + float(sys.argv[3] if len(sys.argv) > 3 else 120)

srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("0.0.0.0", 7778))
srv.settimeout(0.2)
cli = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
cli.settimeout(0.5)

def log(msg):
    print(f"[peer] {msg}", flush=True)

def exchange(ping, pong):
    while time.time() < deadline:
        cli.sendto(ping.encode() + b"\0", (switch_ip, 7777))
        try:
            data, addr = cli.recvfrom(256)
        except (socket.timeout, ConnectionRefusedError):
            continue
        text = data.rstrip(b"\0").decode(errors="replace")
        log(f"{ping} -> '{text}' from {addr[0]}:{addr[1]}")
        return text == pong
    log(f"{ping}: no answer")
    return False

ok = exchange("ping1", "pong1") and exchange("ping2", "pong2")
if ok:
    cli.sendto(b"done\0", (switch_ip, 7777))

joins = 0
while joins < joins_expected and time.time() < deadline:
    try:
        data, addr = srv.recvfrom(256)
    except socket.timeout:
        continue
    text = data.rstrip(b"\0").decode(errors="replace")
    log(f"7778 <- '{text}' from {addr[0]}:{addr[1]}")
    if text == "modlist":
        srv.sendto(b"welcome\0", addr)
        joins += 1

log(f"host exchange: {'ok' if ok else 'FAILED'}, joins answered: {joins}/{joins_expected}")
sys.exit(0 if ok and joins == joins_expected else 1)
