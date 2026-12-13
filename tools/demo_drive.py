# Drive the QNX guest over qemu stdio: boot, start demo, capture FAULT.
import subprocess, sys, time, os

OUT = r"C:\Users\mzaki\hackathon\aegis\vm\output"
QEMU = r"C:\Users\mzaki\qemu-portable\qemu-system-x86_64.exe"
CONSOLE = os.path.join(OUT, "console.txt")
# QEMU_OPTIONS is empty; flags mirror mkqnximage runimage (WinNT: drop bridge net)
ARGS = [QEMU, "-m", "1024", "-smp", "4", "-cpu", "max",
        "-drive", "file=C:/Users/mzaki/hackathon/aegis/vm/output/disk-qemu.vmdk,if=ide,id=drv0",
        "-kernel", "C:/Users/mzaki/hackathon/aegis/vm/output/ifs.bin",
        "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0",
        "-nographic", "-serial", "mon:stdio"]

def wait_for_prompt(f, fh, timeout=150):
    markers = (b"login:", b"# ", b"'s password", b"Welcome to QNX", b"qnxboot")
    start = time.time()
    while time.time() - start < timeout:
        size = os.path.getsize(f)
        if size > 0:
            with open(f, "rb") as g:
                g.seek(max(0, size - 4096))
                chunk = g.read()
            for m in markers:
                if m in chunk:
                    return m, chunk
        time.sleep(1)
    return None, b""

# reopen guest console fresh
if os.path.exists(CONSOLE):
    os.remove(CONSOLE)
log = open(CONSOLE, "wb", buffering=0)
print("starting qemu...", flush=True)
p = subprocess.Popen(ARGS, cwd=OUT, stdin=subprocess.PIPE,
                     stdout=log, stderr=subprocess.STDOUT,
                     creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)

m, chunk = wait_for_prompt(CONSOLE, p)
print("PROMPT-MARKER:", m, flush=True)
tail = chunk[-600:].decode(errors="replace")
print("CONSOLE TAIL:", tail, flush=True)

def send(cmd, wait=5):
    print(f">>> {cmd}", flush=True)
    p.stdin.write((cmd + "\n").encode())
    p.stdin.flush()
    time.sleep(wait)

send("export PATH=/usr/bin:$PATH", 2)
send("echo /usr/bin/aegis_*", 5)          # do the binaries exist?
send("aegis_supervisor &", 6)
send("aegis_pump &", 25)
send("cat /dev/aegis", 5)                 # expect RUN
time.sleep(20)                            # let UDP RUN beats accumulate
send("slay aegis_pump && cat /dev/aegis > /tmp/f1.txt && cat /dev/aegis > /tmp/f2.txt && cat /dev/aegis > /tmp/f3.txt", 8)
send("cat /tmp/f1.txt /tmp/f2.txt /tmp/f3.txt", 6)
send("cat /dev/aegis", 6)                 # expect FAULT still
send("echo DEMO_DONE", 3)
send("slay aegis_supervisor", 2)
with open(CONSOLE, "rb") as g:
    data = g.read().decode(errors="replace")
print("===CONSOLE-END===")
print(data[-8000:])
