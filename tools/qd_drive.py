# qd_drive.py - drive the QNX guest: boot, run the full QDecide scenario,
# kill the health evaluator mid-run (dropout injection at guest t=10 s),
# wait for the fusion summary, capture the console.
import subprocess, sys, time, os

BASE = r"C:\Users\mzaki\hackathon\qdecide"
OUT = os.path.join(BASE, "vm", "output")
QEMU = r"C:\Users\mzaki\qemu-portable\qemu-system-x86_64.exe"
CONSOLE = os.path.join(OUT, "console.txt")
ARGS = [QEMU, "-m", "1024", "-smp", "4", "-cpu", "max",
        "-drive", "file=C:/Users/mzaki/hackathon/qdecide/vm/output/disk-qemu.vmdk,if=ide,id=drv0",
        "-kernel", "C:/Users/mzaki/hackathon/qdecide/vm/output/ifs.bin",
        "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0",
        "-nographic", "-serial", "mon:stdio"]

def wait_for_prompt(fh, timeout=240):
    markers = (b"login:", b"# ", b"Welcome to QNX", b"qnxboot")
    start = time.time()
    while time.time() - start < timeout:
        size = os.path.getsize(fh)
        if size > 0:
            with open(fh, "rb") as g:
                g.seek(max(0, size - 4096))
                chunk = g.read()
            for m in markers:
                if m in chunk:
                    return m, chunk
        time.sleep(1)
    return None, b""

if os.path.exists(CONSOLE):
    os.remove(CONSOLE)
log = open(CONSOLE, "wb", buffering=0)
print("starting qemu...", flush=True)
p = subprocess.Popen(ARGS, cwd=OUT, stdin=subprocess.PIPE,
                     stdout=log, stderr=subprocess.STDOUT,
                     creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)
m, chunk = wait_for_prompt(CONSOLE, timeout=240)
print("PROMPT-MARKER:", m, flush=True)

def send(cmd, wait=2):
    print(">>> " + cmd, flush=True)
    p.stdin.write((cmd + "\n").encode())
    p.stdin.flush()
    time.sleep(wait)

send("export PATH=/usr/bin:$PATH")
send("echo /usr/bin/fusion /usr/bin/sensors", 3)
send("fusion &", 3)
send("evaluator_p & evaluator_h & evaluator_c &", 3)
send("(sleep 12; slay evaluator_h) &", 1)   # dropout lands in recovery phase
send("sensors &", 3)
time.sleep(100)                              # scenario: ~30 guest-s under TCG
send("echo DEMO_DONE", 3)
send("slay fusion sensors evaluator_p evaluator_c", 3)
with open(CONSOLE, "rb") as g:
    data = g.read().decode(errors="replace")
print("===CONSOLE-END===")
print(data[-9000:])
