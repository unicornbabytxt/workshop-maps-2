# Stand-in for Rocket League hosting on this PC: answers every packet, telling players apart by address.
import socket, sys
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(("127.0.0.1", int(sys.argv[1])))
seen = {}
while True:
    d, a = s.recvfrom(4096)
    seen.setdefault(a, len(seen) + 1)
    s.sendto(b"player%d:" % seen[a] + d, a)
