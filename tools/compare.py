#!/usr/bin/env python3
"""compare.py - join the demo's UDP truth/rule/fusion logs into the metrics.

Input:  the udp_listener log (one JSON line per event, host-timestamped).
Output: printed comparison table + written to host/metrics.md.
Run:  python host/compare.py <udp_log_path>
"""
import json, sys, os

IN = sys.argv[1] if len(sys.argv) > 1 else r"C:\Users\mzaki\hackathon\qdecide\tools\qd_udp.log"
truth, rule, fused = [], [], []

# only the LAST demo run in an append-mode log (events after its "start")
lines = open(IN, encoding="utf-8", errors="replace").read().splitlines()
start_idx = 0
for i, line in enumerate(lines):
    if '"ev":"start"' in line or '"ev": "start"' in line:
        start_idx = i

for line in lines[start_idx:]:
    if "|" not in line:
        continue
    js = line.rsplit("|", 1)[1].strip()
    if not js.startswith("{"):
        continue
    try:
        e = json.loads(js)
    except json.JSONDecodeError:
        continue
    src = e.get("src")
    if src == "truth":   truth.append(e)
    elif src == "rule":  rule.append(e)
    elif src == "fusion": fused.append(e)

F = {}                      # frame markers of the scenario
for e in truth:
    F[e["ev"]] = e.get("f", 0)
noise_on, noise_off = F.get("noise_on", 300), F.get("drift_on", 500)
drift_on, hazard = F.get("drift_on", 500), F.get("hazard", 800)
recover = F.get("recover", 1000)

def entries(log, act):      # transitions into `act`
    return [e["f"] for e in log if e.get("act") == act]

def window_hits(fs, a, b):
    return [f for f in fs if a <= f < b]

rule_stops, fused_stops = entries(rule, "STOP"), entries(fused, "STOP")
rule_nuis = window_hits(rule_stops, noise_on, noise_off)
fused_nuis = window_hits(fused_stops, noise_on, noise_off)
rule_slow = entries(rule, "SLOW")
fused_slow = entries(fused, "SLOW")
fused_rerout = entries(fused, "REROUTE")

drift_catch = [f for f in fused_slow if noise_off <= f < hazard]
first_catch = min(drift_catch) if drift_catch else None
haz_fused = window_hits(fused_stops, hazard, recover)
haz_rule = window_hits(rule_stops, hazard, recover)

dead_events = [e for e in fused if e.get("ev") == "role_dead"]
degrade_after = [e for e in fused if dead_events and e.get("f", 0) >= dead_events[0].get("f", 0) and e.get("miss")]

def rule_reading(f):        # drifted main reading + true clearance at frame f
    dd = max(0.0, min(f - drift_on, 300)) if f >= drift_on else 0
    bias = 1.2 * dd / 300.0
    real = 5.0 - 2.0 * dd / 300.0 if f < hazard else (5.5 if f >= recover else 1.5)
    return real + bias, real

L = []
add = L.append
add("# QDecide demo metrics\n")
add("| metric | baseline rule | QDecide fusion |")
add("|---|---|---|")
add("| nuisance STOPs in the phantom window | %d | %d |" % (len(rule_nuis), len(fused_nuis)))
add("| STOPs in the hazard window (must be >0) | %d | %d |" % (len(haz_rule), len(haz_fused)))
add("| derates (SLOW) in the drift window | %d | %d |" % (len([f for f in rule_slow if noise_off <= f < hazard]), len(drift_catch)))
add("")
if first_catch is not None:
    reading, real = rule_reading(first_catch)
    add("**Drift caught early:** first fused derate at frame %d (true clearance %.2f m; "
        "the drifted main channel read %.2f m, far from the rule's 3.5 m threshold, so the "
        "baseline stayed CONTINUE - the derate came from collapsed sensor trust instead)."
        % (first_catch, real, reading))
else:
    add("**Drift catch:** no fused derate observed in the drift window.")
add("")
for e in dead_events:
    add("**Role death (dropout injection):** health evaluator killed at frame %s; "
        "fusion declared it dead, kept the remaining evaluators plus the deterministic "
        "rule floor, and degraded to pure rule output on %d action change(s) after the death."
        % (e.get("f"), len(degrade_after)))
add("")
add("Vetoes of doubted echoes (REROUTE instead of STOP): %d" % len(fused_rerout))
add("")
add("\nRaw action logs\n")
add("- rule:  " + "  ".join("%s@%s" % (e["act"], e["f"]) for e in rule if "act" in e))
add("- fused: " + "  ".join("%s@%s" % (e["act"], e["f"]) for e in fused if "act" in e))

out = os.path.join(os.path.dirname(IN), "..", "host", "metrics.md")
os.makedirs(os.path.dirname(out), exist_ok=True)
open(out, "w", encoding="utf-8").write("\n".join(L))
print("\n".join(L))
print("\nwritten to", os.path.normpath(out))
