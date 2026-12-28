/* The touchpad's report stream, rebuilt from polls.
 *
 * TI-OS gets every touchpad report from the pad's interrupt. nTune polls the
 * pad, so for each report it only knows that it came after the last poll that
 * did not see it and by the first one that did. TI-OS's pipeline (tipad.c)
 * runs on a 10.254 ms tick, so what decides each pointer step is where the
 * reports fall relative to each other and to the ticks: a constant offset is
 * only another tick phase (as random on the calculator as anywhere), but an
 * offset that wanders during a stroke gives steps TI-OS never makes.
 *
 * The pad reports on its own steady clock. Each poll window bounds the time
 * of a report slot; together they bound the clock (slot n at a + n * per).
 * This module fits that clock to every window of the current touch and puts
 * each report on it, holding the first reports back until the fit is good
 * (TI-OS sends nothing for 10 ticks after a touch begins, so holding costs no
 * latency). The period itself is learned from long strokes.
 *
 * Pure C, no Ndless: checked on a PC against simulated pads and polls. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int x, y;
    bool contact;
    int vx, vy;                     /* Synaptics: the pad's own step for this report */
    int prox;                       /* Synaptics: proximity; < 0 none (lift) */
} PcRep;

/* a report for TI-OS's pipeline, at t_us (the poll clock's ms * 1000) */
typedef void (*PcEmit)(void *ctx, uint32_t t_us, const PcRep *r);

#define PC_OBS 32
#define PC_Q 24

typedef struct {
    int32_t na, nb, lo, hi;         /* slots na..nb came within [lo, hi] (us, from base) */
} PcObs;

typedef struct {
    /* the pad's report period: in use, and whether it was measured */
    uint32_t per;
    bool learned;
    /* this touch */
    bool down, hold;
    bool flagged;                   /* reports come from the pad's interrupt flag (pc_report) */
    uint32_t base;                  /* origin of the times below (us) */
    int nob;
    PcObs ob[PC_OBS];
    int32_t a, a_lo, a_hi;          /* slot 0's time (us): estimate and bounds */
    int32_t pfit, pl, ph;           /* period: estimate and bounds (us) */
    int32_t pa, pp;                 /* the clock reports are given on: slot 0, period */
    int last;                       /* last slot with a report (queued or given) */
    int nq;
    struct { int n; int32_t lo, hi; PcRep r; } q[PC_Q];   /* held reports: slot, window (flag), report */
    PcRep cur;                      /* the pad as last seen */
    /* polls and the pipeline's progress */
    bool have_prev;
    uint32_t prev_p;                /* previous poll (us, the start of its ms) */
    uint32_t adv;                   /* the pipeline's timers have run to this (us) */
    uint32_t last_t;                /* time of the last report given (us) */
    uint32_t reports, refits;       /* counters (diagnostics) */
    int moves, big;                 /* this touch: moves seen, and those of 6 units or more */
} PadClock;

void pc_init(PadClock *c, uint32_t per_us, bool learned);
/* one poll at t_ms: what the pad showed (contact false: no finger) */
void pc_poll(PadClock *c, uint32_t t_ms, const PcRep *seen, PcEmit emit, void *ctx);
/* With the pad's interrupt flag (a flag per report, kept until cleared):
 * pc_report for a report the flag showed between the last look that found it
 * clear (lo_us) and this one (hi_us), with the pad as read right after;
 * pc_quiet for a look that found it clear. Times are hw_us. */
void pc_report(PadClock *c, uint32_t lo_us, uint32_t hi_us, const PcRep *seen, PcEmit emit, void *ctx);
void pc_quiet(PadClock *c, uint32_t now_us, PcEmit emit, void *ctx);
/* how far the pipeline's timers may run at now_us (hw_us): never past a
 * report that may still be placed before that time */
uint32_t pc_settled(const PadClock *c, uint32_t now_us);
/* the pipeline's timers ran to t_us */
void pc_ran(PadClock *c, uint32_t t_us);
