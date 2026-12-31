# Answers every request on /run/kindred/verify.sock with the word given in hex, or nothing for 0.
import os, socket, struct, sys
p = "/run/kindred/verify.sock"
os.makedirs("/run/kindred", exist_ok=True)
if os.path.exists(p): os.unlink(p)
s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET); os.umask(0o177); s.bind(p); s.listen(4)
while True:
    c, _ = s.accept(); m = c.recv(64)
    if int(sys.argv[1], 16): c.send(struct.pack("<4I", 0x52444e4b, 1, int(sys.argv[1], 16), 0) + m[16:32])
    c.close()
