/* fusion.c — the QNX safety-guest fusion node.
 * Per frame: collect the three typed Decisions under a deadline (misses
 * degrade to the deterministic rule; a repeat offender is declared dead and
 * skipped), fuse calibrated evidence, and log graded actions + metrics.
 * The deterministic rule keeps final say as the floor.
 */
#include "qdecide.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct { double mean; long n; } Lat;

static void lat_add(Lat *L, uint64_t pub, uint64_t done)
{
    if (done < pub) return;
    L->mean += ((done - pub) / 1000.0 - L->mean) / ++L->n;
}

typedef struct {
    long n;                    /* frames fully processed */
    long act[ACT__N];          /* fused action histogram */
    long miss[N_EVALS];        /* deadline misses per live role */
    long dead_notice;          /* times a role was declared dead */
    long dead_frames;          /* frames processed with any dead role */
    long veto;                 /* phantom vetoes of rule STOPs */
    long early_derate;         /* fused SLOW while rule said CONTINUE */
    long degrade;              /* frames degraded to pure rule output */
    long disagree;             /* frames where fused action != rule action */
} Met;

int main(void)
{
    int shm = shm_open(QD_SHM, O_RDWR, 0666);
    if (shm < 0) { perror("shm_open"); return 1; }
    Ctl *c = mmap(NULL, sizeof(Ctl), PROT_READ | PROT_WRITE, MAP_SHARED, shm, 0);
    if (c == MAP_FAILED) { perror("mmap"); return 1; }
    while (c->magic != QD_MAGC) ;              /* wait for publisher init */
    int fd = udp_open();
    printf("fusion: up\n");

    uint64_t done = 0;
    Lat lat_collect = { 0 }, lat_action = { 0 };
    Met m; memset(&m, 0, sizeof m);
    int act_prev = ACT_CONT;
    int dead = 0;                              /* bitmask of dead roles */
    int streak[3] = { 0 };

    while (done < QD_FRAMES) {
        uint64_t w = c->wseq;
        if (w <= done) {
            if (!c->run) break;
            struct timespec ts = { 0, 2 * 1000 * 1000 };
            nanosleep(&ts, NULL);
            continue;
        }
        for (uint64_t f = done + 1; f <= w; f++) {
            Slot *sl = slot_for(c, f);
            if (sl->seq != f) continue;              /* ring overwrite */
            m.n++;
            uint64_t t0 = sl->in.t_ns;

            /* collect: wait only for living evaluators */
            int wait_mask = 0x7 & ~dead;
            while ((sl->mask & wait_mask) != wait_mask &&
                   now_ns_u() - t0 < QD_DEC_TMO_US * 1000ull) {
                struct timespec ts = { 0, 200 * 1000 };
                nanosleep(&ts, NULL);
            }
            lat_add(&lat_collect, t0, now_ns_u());

            int have = sl->mask & 0x7;
            int notready = 0x7 & ~have;
            int missed_live = notready & ~dead;
            for (int r = 0; r < N_EVALS; r++) {
                if (missed_live & (1u << r)) {
                    m.miss[r]++;
                    if (++streak[r] >= QD_MISS_LIM && !(dead & (1u << r))) {
                        dead |= 1u << r;
                        m.dead_notice++;
                        udp_sendf(fd, "{\"src\":\"fusion\",\"ev\":\"role_dead\",\"f\":%llu,\"role\":\"%s\"}",
                                  (unsigned long long)f, role_name[r]);
                    }
                }
                /* rule stand-in keeps fused output sane for absent decisions */
                if (notready & (1u << r)) {
                    sl->d[r].ready = 2;
                    sl->d[r].p =
                        r == ROLE_P ? (rule_action(sl->in.dist_m) == ACT_STOP ? 0.99 : 0.01)
                                    : (r == ROLE_H ? 1.0 : 0.0);
                }
            }
            for (int r = 0; r < N_EVALS; r++)
                if (!(missed_live & (1u << r))) streak[r] = 0;
            if (dead) m.dead_frames++;

            /* ---- fuse ---- */
            int rule = rule_action(sl->in.dist_m);
            double pP = sl->d[ROLE_P].p, pH = sl->d[ROLE_H].p, pC = sl->d[ROLE_C].p;
            int act;
            if (missed_live) {
                act = rule;                          /* degrade to rule floor */
                m.degrade++;
            } else {
                if (pP > 0.70 || rule == ACT_STOP) act = ACT_STOP;
                else if (pH < 0.5)                 act = ACT_SLOW;
                else if (pC > 0.75)                act = ACT_SLOW;
                else if (rule == ACT_SLOW)         act = ACT_SLOW;
                else                               act = ACT_CONT;
                if (rule == ACT_STOP && !missed_live &&
                    (pP < 0.5 || pH < 0.5)) {      /* doubted echo, no stop */
                    act = ACT_REROUTE;
                    m.veto++;
                }
                if (act == ACT_SLOW && rule == ACT_CONT) m.early_derate++;
                if (act != rule) m.disagree++;
            }
            m.act[act]++;

            if (act != act_prev) {
                udp_sendf(fd,
                    "{\"src\":\"fusion\",\"f\":%llu,\"act\":\"%s\",\"pP\":%.3f,\"pH\":%.3f,\"pC\":%.3f,\"miss\":%d,\"dead\":%d}",
                    (unsigned long long)f, act_name[act], pP, pH, pC,
                    missed_live ? 1 : 0, dead ? 1 : 0);
                act_prev = act;
            }
            lat_add(&lat_action, t0, now_ns_u());
        }
        done = w;
    }

    /* ---- summary (truth-free; host compare joins it with truth) ---- */
    printf("\n==== fusion summary ====\n");
    printf("frames_processed     %ld\n", m.n);
    for (int a = 0; a < ACT__N; a++)
        printf("action_%-8s %ld\n", act_name[a], m.act[a]);
    for (int r = 0; r < N_EVALS; r++)
        printf("misses_%-10s %ld\n", role_name[r], m.miss[r]);
    printf("dead_notices         %ld\n", m.dead_notice);
    printf("dead_frames          %ld\n", m.dead_frames);
    printf("phantom_vetoes       %ld\n", m.veto);
    printf("early_derates        %ld\n", m.early_derate);
    printf("degraded_frames      %ld\n", m.degrade);
    printf("disagreement_frames  %ld\n", m.disagree);
    printf("lat_collect_us_mean  %.1f\n", lat_collect.mean);
    printf("lat_action_us_mean   %.1f\n", lat_action.mean);
    udp_sendf(fd, "{\"src\":\"fusion\",\"ev\":\"summary\"}");
    return 0;
}
