/* padsim: nTune's report rebuild (src/padclock.c) against TI-OS, on a simulated pad.
 *
 * A pad reports a stroke on its own clock. TI-OS's pipeline (src/tipad.c) gets
 * every report at its true time. nTune either watches the pad's interrupt flag
 * (flag: looks every 0.15-0.25 ms between other work, now and then a busy
 * stretch of up to 8 ms without one; flag-live: between frames it sleeps until
 * TI-OS's next tick, and once a touch has begun looks continuously, every 10 us)
 * or, if the flag fails, polls the pad (live-fast: between frames it sleeps
 * until TI-OS's next tick, and once a touch has begun reads the pad about every
 * millisecond; frozen: every 6-7 ms; live: 2, 11, 10, 10, 8 ms, as measured in
 * Firebird; slow: 2 to 32 ms). It rebuilds the reports with padclock and runs the
 * same pipeline on them, on the same ticks as TI-OS. "same": the share of tick
 * phases (and poll patterns) where nTune's steps are exactly TI-OS's. "mix": the
 * share of outcomes that would have to change for nTune's mix of step sequences
 * over all phases to equal TI-OS's (0%: the same pointer, statistically).
 *
 * usage: padsim STROKES PERIOD_US SYN POLLS [SEEDS] [JITTER_US]
 * STROKES: "d x y; g dx dy n; l; w ms" (down, n reports each moving dx dy, lift, wait)
 * TAP=1: tapping to click on, pointer showing (clicks count as outcomes too)
 * build: cc -O2 -o padsim padsim.c ../../src/tipad.c ../../src/padclock.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/tipad.h"
#include "../../src/padclock.h"

typedef struct { uint32_t t; int x, y, c, vx, vy, prox; } Rep;
static Rep tru[4096];
static int ntru, syn, polls;
static unsigned rs = 1;
static unsigned rnd(void) { rs = rs * 1103515245u + 12345u; return (rs >> 8) & 0xFFFFFF; }

static void make_truth(char *script, uint32_t per, int jit)
{
    uint32_t t = 100000;
    int x = 0, y = 0;
    for (char *tok = strtok(script, ";"); tok; tok = strtok(NULL, ";")) {
        char k;
        int a = 0, b = 0, n = 1;
        if (sscanf(tok, " %c %d %d %d", &k, &a, &b, &n) < 1) continue;
        if (k == 'd') {
            x = a, y = b;
            tru[ntru++] = (Rep){t, x, y, 1, 0, 0, 47};
            t += per;
        } else if (k == 'g') {
            for (int i = 0; i < (n < 1 ? 1 : n) && ntru < 4000; ++i) {
                int vx = a / 4, vy = b / 4;   /* Firebird's Synaptics model: trunc(delta / 4) */
                x += a, y += b;
                uint32_t j = jit ? (uint32_t)(rnd() % (2u * (unsigned)jit + 1)) - (uint32_t)jit : 0;
                tru[ntru++] = (Rep){t + j, x, y, 1, vx, vy, 47};
                t += per;
            }
        } else if (k == 'l') {
            tru[ntru++] = (Rep){t, x, y, 0, 0, 0, -1};
            t += per;
        } else if (k == 'w') t += (uint32_t)a * 1000u;
    }
}

typedef struct { int n; int d[256][2]; } Steps;
static void take(TiPad *p, Steps *s)
{
    int dx, dy, tp;
    if (tipad_take(p, &dx, &dy, &tp) && s->n < 255) {
        if (dx || dy) s->d[s->n][0] = dx, s->d[s->n][1] = dy, ++s->n;
        if (tp) s->d[s->n][0] = 9999, s->d[s->n][1] = tp, ++s->n;   /* a tap click */
    }
}
static void feed(TiPad *p, uint32_t t, int x, int y, int c, int vx, int vy, int prox)
{
    if (syn) tipad_report_raw_us(p, t, x, y, c, vx, vy, vx || vy, c ? prox : -1);
    else tipad_report_us(p, t, x, y, c);
}
static void pipeline(TiPad *p, uint32_t phase)
{
    tipad_init(p, 2328, 1691, 2);
    if (syn) tipad_pad(p, true);
    tipad_grid(p, phase);
    if (getenv("TAP")) {                  /* "Enable tapping to click", pointer showing */
        p->tap_click = true;
        tipad_wake(p, tru[0].t / 1000u - 50);
    }
}

static void ti_os(uint32_t phase, Steps *s)
{
    TiPad p;
    pipeline(&p, phase);
    s->n = 0;
    for (int i = 0; i < ntru; ++i) {
        for (uint32_t u = i ? tru[i - 1].t + 1000 : tru[i].t; (int32_t)(tru[i].t - u) > 0; u += 1000) tipad_advance_us(&p, u), take(&p, s);
        feed(&p, tru[i].t, tru[i].x, tru[i].y, tru[i].c, tru[i].vx, tru[i].vy, tru[i].prox);
        take(&p, s);
    }
    for (uint32_t u = tru[ntru - 1].t; u < tru[ntru - 1].t + 600000; u += 1000) tipad_advance_us(&p, u), take(&p, s);
}

static TiPad *np;
static Steps *ns;
static void out(void *ctx, uint32_t t, const PcRep *r)
{
    (void)ctx;
    feed(np, t, r->x, r->y, r->contact, r->vx, r->vy, r->prox);
    take(np, ns);
}

static int flagmode;   /* 1: flag, looks all the time; 2: flag-live, frames until a touch begins */
static uint32_t next_poll(uint32_t t, int *pat)
{
    static const int g[5] = {2, 11, 10, 10, 8};
    if (polls == 0) return t + 6000 + rnd() % 1000;
    if (polls == 1) return t + (uint32_t)g[(*pat)++ % 5] * 1000u + rnd() % 1000;
    unsigned r = rnd() % 100;
    return t + (r < 60 ? 2000 + rnd() % 6000 : r < 90 ? 8000 + rnd() % 10000 : 18000 + rnd() % 14000);
}

/* nTune with the pad's flag: a look sees whether a report came since the flag was cleared */
static void ntune_flag(uint32_t phase, unsigned seed, uint32_t per, Steps *s)
{
    TiPad p;
    PadClock pc;
    pipeline(&p, phase);
    pc_init(&pc, per, true);
    s->n = 0;
    np = &p, ns = s;
    rs = seed * 2654435761u + 7;
    int read = -1, flag_upto = -1;                  /* reports read; reports whose flag was cleared */
    uint32_t t = tru[0].t - 5000 - rnd() % 7000, end = tru[ntru - 1].t + 600000, clear = t;
    bool touching = false;
    int k = -1;
    while ((int32_t)(t - end) < 0) {
        while (k + 1 < ntru && (int32_t)(tru[k + 1].t - t) <= 0) ++k;   /* the last report by now */
        if (k > flag_upto) {                        /* the flag is up: read the pad, then clear it */
            int vx = 0, vy = 0;
            for (int i = read + 1; i <= k; ++i)
                if (tru[i].c) vx += tru[i].vx, vy += tru[i].vy;
            read = flag_upto = k;
            PcRep r = {tru[k].x, tru[k].y, tru[k].c != 0, vx, vy, tru[k].c ? 47 : -1};
            pc_report(&pc, clear, t, &r, out, NULL);
            clear = t + 30;                         /* the read takes a moment */
            touching = tru[k].c != 0;
        } else {
            pc_quiet(&pc, t, out, NULL);
            clear = t;
        }
        uint32_t st = pc_settled(&pc, t);
        tipad_advance_us(&p, st);
        pc_ran(&pc, st);
        take(&p, s);
        /* the next look */
        if (flagmode == 2 && !touching && !pc.down) {   /* asleep until TI-OS's next tick */
            int64_t d = (int32_t)(t - phase), k = (d * 32 - (d < 0 ? 328124 : 0)) / 328125 + 1;
            uint32_t nt = phase + (uint32_t)(k * 328125 / 32);
            t = (int32_t)(nt - t) > 0 ? nt : t + 1;
        }
        else if (rnd() % 1000 < 3) t += 2000 + rnd() % 6000;                 /* busy elsewhere for a while */
        else t += flagmode == 2 ? 10 : 150 + rnd() % 100;                   /* spinning; or looks between other work */
    }
}

static void ntune(uint32_t phase, unsigned seed, uint32_t per, Steps *s)
{
    if (flagmode) {
        ntune_flag(phase, seed, per, s);
        return;
    }
    TiPad p;
    PadClock pc;
    pipeline(&p, phase);
    pc_init(&pc, per, true);
    s->n = 0;
    np = &p, ns = s;
    rs = seed * 2654435761u + 7;
    int pat = (int)(seed % 5), read = -1;
    uint32_t tp = tru[0].t - 5000 - rnd() % 7000, end = tru[ntru - 1].t + 600000;
    while ((int32_t)(tp - end) < 0) {
        int k = -1, vx = 0, vy = 0;
        for (int i = 0; i < ntru && (int32_t)(tru[i].t - tp) <= 0; ++i) k = i;
        for (int i = read + 1; i <= k; ++i)
            if (tru[i].c) vx += tru[i].vx, vy += tru[i].vy;   /* the velocity registers clear when read */
        read = k;
        PcRep r = {k < 0 ? 0 : tru[k].x, k < 0 ? 0 : tru[k].y, k >= 0 && tru[k].c, vx, vy, k >= 0 && tru[k].c ? 47 : -1};
        pc_poll(&pc, tp / 1000u, &r, out, NULL);
        uint32_t nx;
        if (polls == 3) {
            /* live-fast: asleep until TI-OS's next tick, polling about every
             * millisecond once a touch has begun */
            if (pc.down || r.contact) nx = tp + 1000u + rnd() % 300u;
            else {
                int64_t d = (int32_t)(tp - phase), kk = (d * 32 - (d < 0 ? 328124 : 0)) / 328125 + 1;
                nx = phase + (uint32_t)(kk * 328125 / 32);
                if ((int32_t)(nx - tp) <= 0) nx = tp + 1;
            }
        } else if (polls == 4) nx = tp + (pc.down || r.contact ? 2500u + rnd() % 1000u : 6000u + rnd() % 1000u);   /* frozen-fast */
        else nx = next_poll(tp, &pat);
        for (uint32_t u = tp; (int32_t)(nx - u) > 0; u += 500) {   /* the loop runs the timers between polls */
            uint32_t st = pc_settled(&pc, u);
            tipad_advance_us(&p, st);
            pc_ran(&pc, st);
            take(&p, s);
        }
        tp = nx;
    }
}

static int key(char keys[][512], int *nk, const Steps *s)
{
    char b[512];
    size_t o = 0;
    b[0] = 0;
    for (int i = 0; i < s->n && o + 16 < sizeof b; ++i) o += (size_t)snprintf(b + o, sizeof b - o, "%d,%d ", s->d[i][0], s->d[i][1]);
    for (int i = 0; i < *nk; ++i)
        if (!strcmp(keys[i], b)) return i;
    if (*nk == 1024) return -1;
    strcpy(keys[*nk], b);
    return (*nk)++;
}

int main(int argc, char **argv)
{
    if (argc < 5) return fprintf(stderr, "usage: padsim STROKES PERIOD_US SYN flag|flag-live|frozen|live|live-fast|slow [SEEDS] [JITTER_US]\n"), 1;
    static char script[65536], keys[1024][512];
    FILE *f = fopen(argv[1], "r");
    if (!f) return 1;
    script[fread(script, 1, sizeof script - 1, f)] = 0;
    fclose(f);
    uint32_t per = (uint32_t)atoi(argv[2]);
    syn = atoi(argv[3]);
    polls = !strcmp(argv[4], "live") ? 1 : !strcmp(argv[4], "slow") ? 2 : !strcmp(argv[4], "live-fast") ? 3 : !strcmp(argv[4], "frozen-fast") ? 4 : 0;
    flagmode = !strcmp(argv[4], "flag") ? 1 : !strcmp(argv[4], "flag-live") ? 2 : 0;
    int seeds = argc > 5 ? atoi(argv[5]) : 4, jit = argc > 6 ? atoi(argv[6]) : 200;
    rs = 99;
    make_truth(script, per, jit);
    static int cnt[2][1024];
    int nk = 0, tot = 0, same = 0;
    for (uint32_t ph = 0; ph < 10254; ph += 128)
        for (int sd = 0; sd < seeds; ++sd, ++tot) {
            Steps a, b;
            ti_os(ph, &a);
            ntune(ph, (unsigned)(sd + 1) * 7919u + ph, per, &b);
            int ka = key(keys, &nk, &a), kb = key(keys, &nk, &b);
            same += ka == kb;
            if (ka != kb && getenv("DIFF")) printf("  phase %u seed %d: TI-OS %s | nTune %s\n", ph, sd, keys[ka], keys[kb]);
            if (ka >= 0) ++cnt[0][ka];
            if (kb >= 0) ++cnt[1][kb];
        }
    int d = 0;
    for (int k = 0; k < nk; ++k) d += abs(cnt[0][k] - cnt[1][k]);
    printf("%s, %u us reports, %s pad, %s: same %.1f%%, mix %.1f%%\n", argv[1], per, syn ? "Synaptics" : "CapTIvate", argv[4],
           100.0 * same / tot, 50.0 * d / tot);
    if (getenv("SHOW"))
        for (int k = 0; k < nk; ++k) printf("  TI-OS %4d  nTune %4d  %s\n", cnt[0][k], cnt[1][k], keys[k]);
    return 0;
}
