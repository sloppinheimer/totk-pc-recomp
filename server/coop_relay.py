"""Co-op relay: every game connects here over UDP and the relay forwards each player's state to the others.

    python server/coop_relay.py [--port 41900] [--code K7Q2MX4P]

Packets (little-endian), all starting with the header  b'TKCO', version u8, type u8, player id u8, reserved u8:
  1 HELLO    client -> relay: name (16 bytes, NUL padded), then the session code (8 bytes, NUL padded). Answered
             with WELCOME when the code matches --code (any code when --code is not given: the test scripts on one
             PC). Give a code whenever the relay can be reached from the internet: the players then join with
             "<address> <code>".
  2 WELCOME  relay -> client: the client's player id in the header, then the ids and names of everyone else.
  3 STATE    client -> relay -> everyone else: the sender's state (runtime/coop_net.c NetState); the relay only
             writes the sender's id into the header.
  4 LEAVE    relay -> everyone: the player in the header left (said so, or silent for TIMEOUT seconds).
  5 BYE      client -> relay: leaving now.
 11 CTR      client -> relay -> one player (the reserved byte names it) or everyone else (0): contraption
             traffic (runtime/coop_ctr.c). The relay writes the sender's id and keeps the destination byte.
Any player may join or leave at any time; ids 1..MAX_PLAYERS are handed out on HELLO and freed on leave.
"""
import argparse
import heapq
import os
import random
import socket
import struct
import sys
import time

MAGIC, VERSION = b'TKCO', 58
HELLO, WELCOME, STATE, LEAVE, BYE, WORLD, HIT, POSE, OBJS, EPOSE, CTR = 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11
MAX_PLAYERS, TIMEOUT = 8, 5.0
HEADER = struct.Struct('<4sBBBB')


def header(kind, pid, to=0):
    return HEADER.pack(MAGIC, VERSION, kind, pid, to)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--port', type=int, default=41900)
    ap.add_argument('--bad', default=os.environ.get('TOTK_COOP_RELAY_BAD', ''),
                    help='a test network: "<delay ms>,<jitter ms>,<loss percent>" applied to every forwarded game packet '
                         '(also from the environment variable TOTK_COOP_RELAY_BAD)')
    ap.add_argument('--code', default=os.environ.get('TOTK_COOP_RELAY_CODE', ''),
                    help='seat only players whose HELLO carries this code (also TOTK_COOP_RELAY_CODE); none: anyone')
    ap.add_argument('--log', help='write the lines here instead of to the console (for pythonw, which has none)')
    a = ap.parse_args()
    if a.log:
        sys.stdout = sys.stderr = open(a.log, 'w', buffering=1, encoding='utf-8')
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)   # enemy poses come in bursts
    sock.bind(('0.0.0.0', a.port))
    sock.settimeout(0.5)
    bad = [float(x) for x in a.bad.split(',')] if a.bad else None
    held = []   # (due, n, data, addr): packets on their way through the test network
    count = 0
    if bad:
        bad += [0.0] * (3 - len(bad))
        print(f'relay: test network: {bad[0]:.0f} ms delay, up to {bad[1]:.0f} ms more, {bad[2]:.1f} % lost', flush=True)
    players = {}   # addr -> {'id', 'name', 'raw', 'seen'}
    code = a.code.strip().upper().encode()[:8]
    refused = 0
    print(f'relay: listening on UDP {a.port}', flush=True)

    def send(data, addr):
        # A send can fail (the network gone for a moment, a peer unreachable): only recvfrom was guarded, and a
        # failed send ended the relay for everyone (code review, 2026-11-06).
        try:
            sock.sendto(data, addr)
        except OSError as e:
            print(f'relay: could not send to {addr[0]}:{addr[1]}: {e}', flush=True)

    def leave(addr, why):
        p = players.pop(addr)
        print(f'relay: player {p["id"]} "{p["name"]}" left ({why}); {len(players)} connected', flush=True)
        for other in players:
            send(header(LEAVE, p['id']), other)

    while True:
        if held:   # (send what is due; wake for the next one)
            t = time.monotonic()
            while held and held[0][0] <= t:
                _, _, d, to_addr = heapq.heappop(held)
                send(d, to_addr)
            sock.settimeout(max(0.0005, min(0.5, held[0][0] - t)) if held else 0.5)
        try:
            data, addr = sock.recvfrom(8192)
        except socket.timeout:
            data, addr = None, None
        except ConnectionResetError:   # Windows reports an unreachable earlier peer this way
            continue
        except OSError as e:
            if getattr(e, 'winerror', 0) != 10040: raise   # WSAEMSGSIZE: a datagram over 8192 bytes, which no game sends
            data, addr = None, None   # (the time-outs below still run)
        now = time.monotonic()
        for other in [k for k, p in players.items() if now - p['seen'] > TIMEOUT]:
            leave(other, 'timed out')
        if not data or len(data) < HEADER.size:
            continue
        magic, version, kind, _, to = HEADER.unpack_from(data)
        if magic != MAGIC or version != VERSION:
            continue
        if kind == HELLO:
            raw = data[HEADER.size:HEADER.size + 16].split(b'\0')[0]
            raw = bytes(b if b >= 0x20 and b != 0x7f else 0x3f for b in raw)   # control bytes: '?' (log lines)
            name = raw.decode('utf-8', 'replace')
            if addr not in players and code and data[HEADER.size + 16:HEADER.size + 24].split(b'\0')[0].upper() != code:
                refused += 1
                if refused <= 5 or refused % 1000 == 0:
                    print(f'relay: a HELLO from {addr[0]} without the session code was refused ({refused} so far)', flush=True)
                continue
            if addr not in players:
                used = {p['id'] for p in players.values()}
                free = [i for i in range(1, MAX_PLAYERS + 1) if i not in used]
                if not free:
                    refused += 1
                    if refused <= 5 or refused % 1000 == 0:
                        print(f'relay: {addr} refused: {MAX_PLAYERS} players already', flush=True)
                    continue
                players[addr] = {'id': free[0], 'name': name, 'raw': raw, 'seen': now}
                print(f'relay: player {free[0]} "{name}" joined from {addr[0]}:{addr[1]}; {len(players)} connected', flush=True)
            me = players[addr]
            me['seen'] = now
            others = b''.join(struct.pack('<B16s', p['id'], p['raw']) for k, p in players.items() if k != addr)
            send(header(WELCOME, me['id']) + others, addr)
        elif kind in (STATE, WORLD, HIT, POSE, OBJS, EPOSE, CTR) and addr in players:
            me = players[addr]
            me['seen'] = now
            to = to if kind == CTR else 0   # CTR: one player, or everyone else when 0
            out = header(kind, me['id'], to) + data[HEADER.size:]
            for other, p in players.items():
                if other != addr and (not to or p['id'] == to):
                    if not bad:
                        send(out, other)
                    elif random.random() * 100 >= bad[2]:
                        count += 1
                        heapq.heappush(held, (now + (bad[0] + random.random() * bad[1]) / 1000, count, out, other))
        elif kind == BYE and addr in players:
            leave(addr, 'said bye')


if __name__ == '__main__':
    main()
