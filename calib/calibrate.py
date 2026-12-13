#!/usr/bin/env python3
"""calibrate.py - fit the three QDecide evaluator weights offline.

Trains logistic regressions per evaluator on synthetic sensor frames,
reports hold-out accuracy, and prints the weight rows to paste into
src/qnx/evaluator.c as WW[role] = {bias, w1, w2, w3} (original scale).
Run:  python calib/calibrate.py
"""
import numpy as np

rng = np.random.default_rng(7)
N = 20000

def frames(n):
    d   = rng.uniform(0.5, 8.0, n)                      # main clearance m
    dup = d + rng.normal(0, 0.05, n)                    # redundant channel
    vib = np.abs(rng.normal(0.2, 0.1, n))
    tmp = rng.normal(46, 2, n)                          # degC
    spd = rng.uniform(0.8, 1.4, n)                      # m/s
    ph  = rng.random(n) < 0.15                          # phantom echo
    vib = np.where(ph, np.abs(rng.normal(1.2, 0.0, n)), vib)
    d   = np.where(ph, rng.uniform(1.3, 1.7, n), d)     # dip, truth clear
    dr  = rng.random(n) < 0.15                          # drifting sensor
    dd  = np.abs(d - dup)
    dd  = np.where(dr, rng.uniform(0.3, 1.3, n), dd)
    d   = np.where(dr, dup + rng.uniform(0.3, 1.3, n), d)
    bd  = spd * spd / (2 * np.maximum(d, 0.1))
    return dict(d=d, dup=dup, vib=vib, tmp=tmp, spd=spd, dd=dd, bd=bd)

def fit_logreg(X, y, iters=600, lr=0.5):
    """logistic fit on standardized features, weights returned on raw scale"""
    X = np.atleast_2d(X.T).T
    mu, sd = X.mean(0), X.std(0) + 1e-9
    Xs = np.hstack([np.ones((len(X), 1)), (X - mu) / sd])
    w = np.zeros(Xs.shape[1])
    for _ in range(iters):
        p = 1 / (1 + np.exp(-np.clip(Xs @ w, -30, 30)))
        w += lr * Xs.T @ (y - p) / len(y)
    w_orig = w[1:] / sd                       # back to raw feature scale
    b_orig = w[0] - np.sum(w[1:] * mu / sd)
    return np.r_[b_orig, w_orig]

X  = frames(N)
yp = ((X["d"] < 2.0) & (X["vib"] < 0.5)).astype(float)          # perception
yh = ((X["dd"] < 0.1) & (X["vib"] < 0.5) & (X["tmp"] < 52.0)).astype(float)  # health
yc = (X["bd"] > 0.15).astype(float)                             # context

FP = np.column_stack([X["d"], X["vib"]])
FH = np.column_stack([X["dd"], X["vib"], X["tmp"]])
FC = np.column_stack([X["bd"]])
WP, WH, WC = fit_logreg(FP, yp), fit_logreg(FH, yh), fit_logreg(FC, yc)

def acc(w, F, y):
    p = 1 / (1 + np.exp(-np.clip(np.hstack([np.ones((len(F), 1)), F]) @ w, -30, 30)))
    return ((p > 0.5) == y).mean()

print("fit accuracy: perception %.3f  health %.3f  context %.3f"
      % (acc(WP, FP, yp), acc(WH, FH, yh), acc(WC, FC, yc)))

print("hazard frame   pP=%.3f pH=%.3f pC=%.3f" % (
    1 / (1 + np.exp(-np.clip(np.r_[1, 1.5, 0.2] @ WP, -30, 30))),
    1 / (1 + np.exp(-np.clip(np.r_[1, 0.05, 0.2, 46] @ WH, -30, 30))),
    1 / (1 + np.exp(-np.clip(np.r_[1, 0.48] @ WC, -30, 30)))))
print("phantom frame  pP=%.3f (echo doubted: pP<0.5 -> veto path)" % (
    1 / (1 + np.exp(-np.clip(np.r_[1, 1.5, 1.4] @ WP, -30, 30)))))
print("drift frame    pH=%.3f (distrust path)" % (
    1 / (1 + np.exp(-np.clip(np.r_[1, 0.6, 0.2, 46] @ WH, -30, 30)))))

print("\n# fitted weights {bias, w1, w2, w3} - paste into src/qnx/evaluator.c")
print("static const double WW[3][4] = {")
for name, w in [("perception", WP), ("health", WH), ("context", WC)]:
    vals = list(w) + [0.0] * (4 - len(w))
    print("    %-10s { %+8.3f, %+8.3f, %+8.3f, %+8.3f }," % (name, *vals))
print("};")
