# QDecide

**QDecide** is a safety-decision prototype for a warehouse robot on **QNX Neutrino 8.0**. Instead of one program deciding everything, three *evaluator* processes each answer exactly one fixed, typed question with a calibrated probability, and a **fusion node** combines them into a graded response — while a simple deterministic rule always keeps final say as a floor.

## The idea in one paragraph

Rule-based safety logic is brittle in both directions: a noisy echo that dips below the stop threshold causes a pointless full stop, and a slowly drifting sensor passes every threshold check right up until a real obstacle. QDecide adds a small decision layer: three tiny evaluators (fitted offline, a few weights, no ONNX runtime needed) each answer one typed question — *Is an obstacle immediate? Is sensing healthy? Does the path warrant slowing?* — as calibrated probabilities over shared memory. The fusion node weighs the evidence, vetoes doubted echoes as REROUTE instead of STOP, derates early when sensor trust collapses, degrades to the rule on missed deadlines, and lets the rule keep final say whenever the fused answer would be less cautious than the rule.

## How to run it

**QNX version: QNX SDP 8.0. Target: QEMU x86_64. Toolchain: qcc - judges rebuild with `-V gcc_ntox86_64`.**

Build (host, SDP 8.0):
```
build.sh            (POSIX sh; QNX_HOST set)     build.bat (Windows; run inside qnxsdp-env.bat)
```

Image + demo:
```
cd vm
mkqnximage --type=qemu --build --noprompt   # injects o/* via vm/local/snippets/ifs_files.custom
mkqnximage --type=qemu --run                # or tools/qd_drive.py (Windows-host friendly)
```
In the guest:
```
fusion & evaluator_p & evaluator_h & evaluator_c &
(sleep 10; slay evaluator_h) &     # dropout injection at t = 10 s
sensors &                          # 1150 frames @ 100 Hz (~11.5 s guest time)
```
All five processes exchange data through a shared-memory ring (`/qdshm`);
log lines go to the host over UDP (10.0.2.2:5555), where
`tools/udp_listener.py` + `tools/compare.py` build the metrics table
(`host/metrics.md`).

## What the demo shows (1150-frame scripted scenario, 100 Hz)

| window | frames | truth | baseline rule | fused |
|---|---|---|---|---|
| nominal | 0-299 | clear aisle | CONTINUE | CONTINUE |
| phantom-echo | 300-499 | aisle clear; 25% of frames read 1.3-1.7 m | several nuisance STOPs | REROUTE (echo doubted, pP<0.5 under high vibration) |
| drift | 500-799 | clearance 5.0→3.0 m; main channel biased +0→1.2 m | stays CONTINUE (reads 4-4.7 m) | SLOW derate once channel disagreement collapses sensor trust (pH<0.5) |
| hazard | 800-999 | 1.5 m obstacle on path | STOP | STOP (evidence pP>0.70 AND rule floor) |
| dropout | t=10 s | health evaluator process killed | n/a | role declared dead, degrade to rule floor |

The table above is the *designed* outcome; `host/metrics.md` records what a run actually measured.

## Files

```
src/qnx/qdecide.h     typed questions, Decision message, SHM ring, UDP status
src/qnx/sensors.c     simulated warehouse-robot frame source + fault injection
src/qnx/evaluator.c   one evaluator process (built 3x: -DQD_ROLE=0|1|2)
src/qnx/fusion.c      fusion node: deadline watch, vetoes, graded actions, metrics
calib/calibrate.py    offline logistic fit that produced the embedded weights
tools/qd_drive.py     drives QEMU + guest script
tools/udp_listener.py host-side UDP collector
tools/compare.py      joins UDP truth/rule/fusion logs into the metrics table
build.sh / build.bat  build all five binaries
vm/local/snippets/ifs_files.custom   binaries injected into the IFS
```

## QNX technologies used

QNX SDP 8.0 toolchain (qcc -V gcc_ntox86_64), mkqnximage image build +
IFS binary injection, QNX Neutrino **shared memory** (shm_open/mmap ring
`/qdshm` shared by five Neutrino processes), CLOCK_MONOTONIC timestamps,
UDP status to the QEMU host alias (10.0.2.2). Evaluators poll the SHM ring;
the deadline monitor and dead-role detection live in the fusion node.
