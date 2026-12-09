"""High-rate bare-OSC spammer: heap churn inside the plugin to force reuse of
the freed drag-payload block (pre-fix crash accelerator)."""
import socket, struct, sys, time, random

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 9110
DUR = float(sys.argv[2]) if len(sys.argv) > 2 else 120.0
ADDRS = ['/fader%d' % i for i in range(1, 9)] + ['/xy1', '/xy2', '/btn1', '/switch1']

def bare(addr, val):
    ab = addr.encode() + b'\0'
    ab += b'\0' * ((4 - len(ab) % 4) % 4)
    return ab + struct.pack('<iif', 0, 0, val)  # typetag ",ff" style minimal

s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
end = time.time() + DUR
n = 0
while time.time() < end:
    for a in ADDRS:
        s.sendto(bare(a, random.random()), ('127.0.0.1', PORT))
        n += 1
    time.sleep(0.002)
print('spam sent: %d' % n)
