/* evaluator.c — one tiny calibrated evaluator per process (built 3 ways).
 * Each answers exactly ONE fixed, typed question with a calibrated p.
 * Weights are fitted offline by calib/calibrate.py and pasted below:
 * the three WW rows are that script's fitted logistic weights.
 */
#include "qdecide.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef QD_ROLE
#error build with -DQD_ROLE=0|1|2 (perception / health / context)
#endif
static const int ROLE = QD_ROLE;

/* fitted weights {bias, w1, w2, w3}; see calib/calibrate.py */
static const double WW[3][4] = {
    /* perception - "Is an obstacle immediate?" (Bool), on (dist, vib):
       real echoes arrive with a quiet chassis; phantom echoes ride on vibration. */
    { 5.685, -2.366, -4.815, 0.0 },
    /* health - "Is sensing healthy?" (Bool), on (channel gap dd, vib, temp):
       |main - redundant| catches slow drift long before thresholds do. */
    { 4.221, -6.359, -3.394, -0.017 },
    /* context - "Does the path warrant slowing?" (Score) on braking demand
       b = v^2/(2d) vs comfort limit 0.15 m/s^2. */
    { -6.427, 39.743, 0.0, 0.0 },
};

static double eval_p(int role, const SlotIn *in)
{
    switch (role) {
    case ROLE_P:
        return squash(WW[0][0] + WW[0][1] * in->dist_m + WW[0][2] * in->vib_g);
    case ROLE_H: {
        double dd = fabs(in->dist_m - in->dup_m);
        return squash(WW[1][0] + WW[1][1] * dd + WW[1][2] * in->vib_g
                      + WW[1][3] * in->temp_c);
    }
    default: {   /* ROLE_C */
        double dd = in->dist_m < 0.1 ? 0.1 : in->dist_m;
        double bd = in->speed_mps * in->speed_mps / (2.0 * dd);
        return squash(WW[2][0] + WW[2][1] * (bd - 0.15));
    }
    }
}

int main(void)
{
    Ctl *c = qd_attach(30);
    if (!c) { fprintf(stderr, "evaluator: ring attach failed\n"); return 1; }
    printf("evaluator %s: up\n", role_name[ROLE]);

    uint64_t f = 1;                              /* next frame to compute */
    for ( ; f; ) {                  /* runs until sensors exits */
        while (c->wseq <= f - 1 && c->run) {     /* wait for a new frame */
            struct timespec ts = { 0, 2 * 1000 * 1000 };
            nanosleep(&ts, NULL);
        }
        if (!c->run && c->wseq <= f - 1) break;
        for (uint64_t s = f; s <= c->wseq; s++) {
            Slot *sl = slot_for(c, s);
            if (sl->seq != s) continue;          /* ring overwrite, skip */
            sl->d[ROLE].qtype = ROLE == ROLE_C ? QT_SCORE : QT_BOOL;
            sl->d[ROLE].p = eval_p(ROLE, &sl->in);
            sl->d[ROLE].done_ns = now_ns_u();
            __sync_synchronize();
            if (sl->seq != s) continue;          /* rewritten mid-frame */
            sl->d[ROLE].ready = 1;
            __sync_fetch_and_or(&sl->mask, 1u << ROLE);
            /* shortcut: a lap between re-check and the mask OR can still mark
               stale ready; closes only with seq-tagged decisions. Upgrade if a
               consumer can stall > 1.28 s (128 slots at 100 Hz). */
            f = s + 1;
        }
    }
    return 0;
}
