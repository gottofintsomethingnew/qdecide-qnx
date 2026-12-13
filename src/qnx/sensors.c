/* sensors.c â€” simulated warehouse-robot sensor stream + fault injection.
 * Publishes frames into the SHM ring, logs the deterministic baseline rule's
 * decisions and ground-truth scenario events to the host over UDP.
 */
#include "qdecide.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <time.h>

enum { F_NOMINAL0 = 0, F_NOISE = 300, F_DRIFT = 500, F_HAZARD = 800,
       F_RECOVER = 1000 };

static double frand(void) { return rand() / (double)RAND_MAX; }
static double gauss(void)   /* cheap sum-of-uniforms */
{
    return (frand() + frand() + frand() + frand() - 2.0) * 1.732;
}

int main(void)
{
    srand(42);
    int shm = shm_open(QD_SHM, O_CREAT | O_RDWR, 0666);
    if (shm < 0) { perror("shm_open"); return 1; }
    ftruncate(shm, sizeof(Ctl));
    Ctl *c = mmap(NULL, sizeof(Ctl), PROT_READ | PROT_WRITE,
                  MAP_SHARED, shm, 0);
    if (c == MAP_FAILED) { perror("mmap"); return 1; }
    memset(c, 0, sizeof *c);
    __sync_synchronize();                      /* init before publishing magic */
    c->magic = QD_MAGC; c->run = 1;

    int fd = udp_open();
    printf("sensors: up, %d frames scripted\n", QD_FRAMES);
    udp_sendf(fd, "{\"src\":\"truth\",\"ev\":\"start\",\"frames\":%d}", QD_FRAMES);

    int rule_prev = ACT_CONT;
    double real = 5.5, bias = 0.0;

    for (int f = 0; f < QD_FRAMES; f++) {
        /* scenario truth */
        double vib = 0.2 + fabs(gauss()) * 0.1;
        if (f >= F_NOISE && f < F_DRIFT) vib = 1.2 + fabs(gauss()) * 0.3;
        double speed = 1.2;

        if (f < F_NOISE)              real = 5.5 + 1.5 * sin(2 * M_PI * f / 400);
        else if (f < F_DRIFT)         real = 5.0;
        else if (f < F_HAZARD)        real = 5.0 - 2.0 * (f - F_DRIFT) / 300.0;
        else if (f < F_RECOVER)       real = 1.5;
        else                          real = 5.5;

        double phantom = 0.0;
        if (f >= F_NOISE && f < F_DRIFT && frand() < 0.25)
            phantom = 99.0;                       /* marker: dip below STOP */
        if (f >= F_DRIFT && f < F_HAZARD)
            bias = 1.2 * (f - F_DRIFT) / 300.0;    /* slow drift ramp in */
        if (f >= F_HAZARD) bias = 0.0;

        SlotIn in = { 0 };
        in.seq = f + 1;                            /* 1-based, 0 = empty */
        in.t_ns = now_ns_u();
        in.dist_m = real + bias + gauss() * 0.05;
        if (phantom > 0) in.dist_m = 1.3 + 0.4 * frand();
        in.dup_m = real + gauss() * 0.05;          /* redundant channel: truth */
        in.speed_mps = speed;
        in.temp_c = 46.0 + 2.0 * sin(2 * M_PI * f / 500);
        in.vib_g = vib;

        Slot *s = slot_for(c, in.seq);
        s->seq = 0;                                /* invalidate while writing */
        s->in = in;
        s->mask = 0;
        for (int r = 0; r < N_EVALS; r++) { s->d[r].ready = 0; s->d[r].p = 0; }
        __sync_synchronize();
        s->seq = in.seq;
        __sync_synchronize();                  /* slot visible before ticker */
        c->wseq = in.seq;

        /* baseline rule (operates on the MAIN channel, as deployed today) */
        int rule = rule_action(in.dist_m);
        if (rule != rule_prev) {
            udp_sendf(fd, "{\"src\":\"rule\",\"f\":%d,\"act\":\"%s\",\"m\":%.3f}",
                      f, act_name[rule], in.dist_m);
            rule_prev = rule;
        }
        /* scenario markers */
        if (f == F_NOISE)  udp_sendf(fd, "{\"src\":\"truth\",\"ev\":\"noise_on\",\"f\":%d}", f);
        if (f == F_DRIFT)  udp_sendf(fd, "{\"src\":\"truth\",\"ev\":\"drift_on\",\"f\":%d}", f);
        if (f == F_HAZARD) udp_sendf(fd, "{\"src\":\"truth\",\"ev\":\"hazard\",\"f\":%d,\"m\":%.2f}", f, real);
        if (f == F_RECOVER) udp_sendf(fd, "{\"src\":\"truth\",\"ev\":\"recover\",\"f\":%d}", f);

        struct timespec ts = { 0, 10 * 1000 * 1000 };  /* 100 Hz */
        nanosleep(&ts, NULL);
    }
    c->run = 0;
    printf("sensors: done\n");
    return 0;
}
