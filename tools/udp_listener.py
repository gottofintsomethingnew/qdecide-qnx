import socket, datetime, sys

out_path = sys.argv[1] if len(sys.argv) > 1 else r"C:\Users\mzaki\hackathon\aegis\demo_udp.txt"
f = open(out_path, "a", buffering=1)
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("127.0.0.1", 5555))
print("listening", flush=True)
while True:
    data, addr = s.recvfrom(65535)
    ts = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S.%f")[:-3]
    f.write(f"{ts} | {addr} | {data.decode(errors='replace').strip()}\n")
