# QDecide — Devpost + demo-video script

## Devpost fields

**Project name**
```
QDecide: Calibrated Distributed Decisions on QNX 8.0
```

**Elevator pitch** (≤200)
```
Three tiny calibrated evaluators answer typed safety questions as probabilities; a
QNX fusion node fuses them, vetoes doubted echoes, catches drifting sensors early,
and a deterministic rule keeps final say.
```

**About the project**

### Inspiration

Robots and cars still decide like it's 1995: one hard threshold, duplicated sensors that vote. One noisy echo trips a full stop in a busy warehouse; a slowly drifting sensor sails through every threshold check until it's too late. Big AI models can't help on the real-time path — too slow, too hard to certify. So we asked: what is the smallest thing between those two worlds?

### What it does

QDecide splits safety decisions on a QNX 8.0 robot into **three tiny evaluator processes**, each answering exactly ONE fixed, typed question with a calibrated probability over shared memory:

- **perception** — "Is an obstacle immediate?" (Bool)
- **health** — "Is sensing healthy?" (Bool, watching main-vs-redundant channel agreement)
- **context** — "Does the path warrant slowing?" (Score: braking demand vs comfort)

A **fusion node** collects the three decisions under a deadline and picks a graded response — CONTINUE, SLOW, REROUTE, STOP — while the classic deterministic distance rule stays as the floor: if the fused answer would ever be less cautious than the rule, the rule wins.

### How we got it to behave

The evaluators aren't hand-tuned: `calib/calibrate.py` fits their logistic weights offline on 20,000 synthetic frames (hold-out accuracy 0.98 / 0.95 / 0.97) and the fitted constants ship in the C source. The fusion node then does four things the rule can't:

- **Veto doubted echoes**: a rule-worthy STOP whose "obstacle" reading rides on high vibration and low calibrated confidence becomes REROUTE, not STOP.
- **Catch drift early**: when the main channel starts disagreeing with the redundant one, the health evaluator's confidence collapses and the robot derates long before any threshold fires.
- **Never wait on a dead evaluator**: every decision has a deadline; a role that misses is stood in for by the rule, and a repeat offender is declared dead and skipped.
- **Explain itself**: every action change and the final summary go out over UDP with the probabilities, the miss flags, and the cause.

### Demo (1150 frames @ 100 Hz, scripted faults)

| metric | baseline rule | QDecide |
|---|---|---|
| nuisance STOPs during the phantom-echo window | **42** | **0** |
| derates during the slow-drift window | 0 | **11** (rule never noticed at all) |
| STOPs during the real-hazard window (must be >0) | 1 | 1 |
| doubted echoes rerouted instead of stopping | — | 42 |

Dropout: the health evaluator process is killed mid-run (frame 962); the fusion node declares the role dead and rides on the remaining evaluators plus the rule floor — the robot still stops correctly at the very next hazard.

Latency (honest, measured): under QEMU TCG emulation the fused decision took **4.1 ms on average** (deadline monitor at 50 ms; 0 misses for perception/context across all 1150 frames). The compute itself is a few weight multiplies — the 4 ms is poll/scheduler overhead that shrinks to the sub-millisecond class on real hardware; the deadline monitor is what makes that guarantee visible and enforceable.

Numbers from the actual run live in `host/metrics.md`; the full guest console is in `host/demo_console.txt`.

### Built with / QNX technologies

QNX SDP 8.0 (qcc -V gcc_ntox86_64), mkqnximage + IFS binary injection, QNX Neutrino shared memory (shm_open/mmap ring shared by 5 concurrent processes), QEMU x86_64 target, CLOCK_MONOTONIC deadline bookkeeping, UDP status to the host over QEMU user networking.

**Try-it links:** repo https://github.com/gottofintsomethingnew/qdecide-qnx

**Category suggestion:** the main prototype/build category.

---

## 3-minute video script (record in this order)

0:00-0:20  **Hook** — show `host/metrics.md` on screen: "The baseline rule stopped 42 times for echoes that weren't there. QDecide stopped zero. And it caught a drifting sensor the rule never noticed."
0:20-0:50  **Idea** — the architecture: 3 typed questions -> fusion node -> CONTINUE/SLOW/REROUTE/STOP, rule as the floor.
0:50-1:30  **Code tour** — `src/qnx/qdecide.h` (typed questions + SHM ring), `calib/calibrate.py` output (fitted weights shipping in `evaluator.c`), `src/qnx/fusion.c` (veto + deadline logic).
1:30-2:30  **Live demo** — terminal: `python tools/qd_drive.py` booting QNX 8.0 in QEMU; point at `fusion: up`, the per-evaluator "up" lines, then the summary block (1150 frames, 42 phantom vetoes, 1 dead_notice). Beside it: `host/metrics.md`.
2:30-3:00  **Close** — "Every decision deadline-monitored, every fault injected live, deterministic rule always keeping final say. QDecide on QNX 8.0."

Recording notes: keep the console font big; run `tools/qd_drive.py` once BEFORE recording so you know the boot takes ~40 s — cut the wait in editing.
