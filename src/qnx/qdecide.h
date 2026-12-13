/* qdecide.h — typed question schema, Decision message, SHM ring.
 * Concept: tiny per-role evaluators answer one fixed typed question each
 * (calibrated probability); a fusion node combines them, watches deadlines,
 * and defers to a deterministic rule whenever confidence is low.
 */
#ifndef QDECIDE_H
#define QDECIDE_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <stdarg.h>

/* ---- typed questions ---- */
enum { QT_BOOL = 0, QT_SCORE, QT_CHOICE };   /* answer shape */
enum { ACT_CONT = 0, ACT_SLOW, ACT_REROUTE, ACT_STOP, ACT__N };
static const char *act_name[ACT__N] = { "CONTINUE", "SLOW", "REROUTE", "STOP" };
enum { ROLE_P = 0, ROLE_H, ROLE_C, N_EVALS }; /* one question per evaluator */
static const char *role_name[N_EVALS] = { "perception", "health", "context" };

/* deterministic fallback rule — always keeps final say */
static inline int rule_action(double dist_m)
{
    if (dist_m < 2.0) return ACT_STOP;
    if (dist_m < 3.5) return ACT_SLOW;
    return ACT_CONT;
}

/* ---- SHM ring ---- */
#define QD_MAGC       0x51444543u          /* "QDEC" */
#define QD_SLOTS      128
#define QD_DEC_TMO_US 50000                /* evaluator deadline (QEMU-tolerant) */
#define QD_MISS_LIM   4                    /* consecutive misses => role dead */
#define QD_SHM        "/qdshm"
#define QD_FRAMES     1150                 /* scripted scenario length */

typedef struct {                 /* frame input, one per sensor tick */
    uint64_t seq;
    uint64_t t_ns;               /* CLOCK_MONOTONIC at publish */
    double   dist_m, dup_m;      /* main + redundant clearance channels */
    double   speed_mps, temp_c, vib_g;
} SlotIn;

typedef struct {                 /* Decision message */
    uint32_t qtype;
    uint32_t ready;              /* 1 once evaluator wrote it */
    double   p;                  /* calibrated probability */
    uint64_t done_ns;            /* completion stamp */
} Decision;

typedef struct {
    volatile uint64_t seq;       /* frame seq this slot holds, 0 = empty */
    SlotIn   in;
    Decision d[N_EVALS];
    volatile uint32_t mask;      /* bit per completed evaluator */
} Slot;

typedef struct {                 /* control block */
    volatile uint32_t magic, run;
    volatile uint64_t wseq;      /* latest published frame seq */
    Slot slots[QD_SLOTS];
} Ctl;

static inline double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}
static inline uint64_t now_ns_u(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
static inline Slot *slot_for(Ctl *c, uint64_t s) { return &c->slots[s % QD_SLOTS]; }

static inline double squash(double x) { return 1.0 / (1.0 + exp(-x)); }

#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>

static inline void qd_delay_ms(int ms)
{
    struct timespec ts = { 0, ms * 1000 * 1000 };
    nanosleep(&ts, NULL);
}

/* attach to (or create, then wait for) the ring initializer; NULL on timeout */
static inline Ctl *qd_attach(int wait_s)
{
    for (int i = 0; i < wait_s * 100; i++) {
        int fd = shm_open(QD_SHM, O_RDWR | O_CREAT, 0666);
        if (fd >= 0) {
            struct stat st;
            if (fstat(fd, &st) == 0 && st.st_size >= (off_t)sizeof(Ctl)) {
                void *m = mmap(NULL, sizeof(Ctl), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
                close(fd);
                if (m != MAP_FAILED)
                    return (Ctl *)m;
            } else {
                close(fd);
            }
        }
        qd_delay_ms(10);
    }
    return NULL;
}

/* UDP status to the host (QEMU user-net: 10.0.2.2 -> host loopback) */
#define QD_UDP_HOST "10.0.2.2"
#define QD_UDP_PORT 5555
#include <sys/socket.h>
#include <arpa/inet.h>
static inline int udp_open(void)
{
    return socket(AF_INET, SOCK_DGRAM, 0);
}
static inline void udp_sendf(int fd, const char *fmt, ...)
{
    if (fd < 0) return;
    char buf[512]; va_list ap;
    va_start(ap, fmt); int n = vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (n <= 0) return;
    struct sockaddr_in a = { 0 };
    a.sin_family = AF_INET;
    a.sin_port = htons(QD_UDP_PORT);
    a.sin_addr.s_addr = inet_addr(QD_UDP_HOST);
    sendto(fd, buf, n, 0, (struct sockaddr *)&a, sizeof a);
}

#endif
