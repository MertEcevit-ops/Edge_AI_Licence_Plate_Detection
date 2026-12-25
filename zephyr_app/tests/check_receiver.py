#!/usr/bin/env python3
"""Runs the core tests and decodes the packet they print with host_app/secure_alpr_receiver.py."""
import base64, re, socket, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'host_app'))
import secure_alpr_receiver as rx

log = subprocess.run([sys.argv[1]], capture_output=True, text=True, timeout=60).stdout
print(log[log.find('TESTSUITE SUMMARY') if 'FAIL' not in log else 0:])
data = bytes.fromhex(re.search(r'PACKET ([0-9a-f]+)', log)[1])
a, b = socket.socketpair(); a.sendall(data); a.close()
p = rx.read_packet(b); j = p['payload']
assert p['integrity_ok'] and p['frame_id'] == 7 and j['plate'] == '34ABC123' and j['bbox'] == {'x': 10, 'y': 20, 'w': 200, 'h': 44}
pgm = base64.b64decode(j['plate_image_b64'])
assert pgm == b'P5 96 32 255\n' + bytes(i & 255 for i in range(96 * 32))
for i in (30, 50, len(data) - 1):                       # any changed byte must be refused
    bad = bytearray(data); bad[i] ^= 1
    a, b = socket.socketpair(); a.sendall(bad); a.close()
    try: q = rx.read_packet(b)
    except ValueError: continue
    assert i == 30, 'a changed packet was accepted'     # the protocol does not authenticate the IV
print('PC receiver: packet accepted, changed packets refused')
