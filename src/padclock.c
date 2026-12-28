/* The touchpad's report stream, rebuilt from polls (see padclock.h). */
#include "padclock.h"
#include <string.h>

#define P_MIN 6000                  /* report periods considered (us) */
#define P_MAX 50000
#define SLACK 1000                  /* a poll is stamped to the ms */
#define JITTER 300                  /* a pad's own clock may wander this much from report to report (us) */

static int32_t slot_t(const PadClock *c, int n) { return c->a + n * c->pfit; }

static int32_t div_floor(int32_t v, int32_t d) { return v >= 0 ? v / d : -((-v + d - 1) / d); }
static int32_t div_ceil(int32_t v, int32_t d) { return v >= 0 ? (v + d - 1) / d : -((-v) / d); }

/* Fit the clock to every window of this touch. Two windows bound the period
 * (the slots between them took at least, and at most, this long); the
 * period used is the one nearest the learned one within all those bounds,
 * then each window bounds slot 0's time. False: no clock fits them all. */
static bool fit(PadClock *c)
{
    int32_t prior = (int32_t)c->per;
    int32_t pl = c->learned ? prior - prior * 3 / 100 : P_MIN;
    int32_t ph = c->learned ? prior + prior * 3 / 100 : P_MAX;
    for (int i = 0; i < c->nob; ++i)
        for (int j = i; j < c->nob; ++j) {
            const PcObs *oi = &c->ob[i], *oj = &c->ob[j];
            if (oj->na > oi->nb) {
                int32_t v = div_ceil(oj->lo - oi->hi, oj->na - oi->nb);
                if (v > pl) pl = v;
            }
            if (oj->nb > oi->na) {
                int32_t v = div_floor(oj->hi - oi->lo, oj->nb - oi->na);
                if (v < ph) ph = v;
            }
        }
    if (pl > ph) return false;
    int32_t per = prior < pl ? pl : prior > ph ? ph : prior;
    int32_t lo = INT32_MIN, hi = INT32_MAX;
    for (int i = 0; i < c->nob; ++i) {
        int32_t l = c->ob[i].lo - c->ob[i].na * per, h = c->ob[i].hi - c->ob[i].nb * per;
        if (l > lo) lo = l;
        if (h < hi) hi = h;
    }
    if (lo > hi + 2) return false;           /* (a us or two is the bounds' rounding) */
    if (lo > hi) lo = hi = lo + (hi - lo) / 2;
    int32_t a = lo + (hi - lo) / 2;
    c->pfit = per;
    c->pl = pl;
    c->ph = ph;
    c->a_lo = lo;
    c->a_hi = hi;
    c->a = a;
    return true;
}

static void drop_oldest(PadClock *c)
{
    memmove(c->ob, c->ob + 1, sizeof c->ob[0] * (size_t)(c->nob - 1));
    --c->nob;
}

/* add a window; false (and nothing changed) if no clock would fit */
static bool observe(PadClock *c, int na, int nb, int32_t lo, int32_t hi)
{
    if (c->nob == PC_OBS) drop_oldest(c);
    int32_t a = c->a, a_lo = c->a_lo, a_hi = c->a_hi, pfit = c->pfit, pl = c->pl, ph = c->ph;
    c->ob[c->nob++] = (PcObs){na, nb, lo, hi};
    if (fit(c)) return true;
    --c->nob;
    c->a = a;
    c->a_lo = a_lo;
    c->a_hi = a_hi;
    c->pfit = pfit;
    c->pl = pl;
    c->ph = ph;
    return false;
}

/* add a window that no clock fits with the others: the pad's clock jumped
 * (or a report was lost); forget the oldest windows until it fits */
static void observe_anyway(PadClock *c, int na, int nb, int32_t lo, int32_t hi)
{
    if (c->nob == PC_OBS) drop_oldest(c);
    c->ob[c->nob++] = (PcObs){na, nb, lo, hi};
    /* again and again: the pad's period is not the one learned, and the
     * slots counted with it are not to be trusted */
    if (++c->refits >= 3 && c->learned) {
        c->learned = false;
        c->ob[0] = c->ob[c->nob - 1];
        c->nob = 1;
    }
    while (!fit(c)) {
        if (c->nob <= 1) {
            int32_t per = (int32_t)c->per, l = lo - na * per, h = hi - nb * per;
            if (l > h) l = h = l + (h - l) / 2;
            c->pfit = c->pl = c->ph = per;
            c->a_lo = l;
            c->a_hi = h;
            c->a = l + (h - l) / 2;
            break;
        }
        drop_oldest(c);
    }
}

/* the latest slot n can come, by the windows (us, from base) */
static int32_t latest(const PadClock *c, int n)
{
    int32_t v = INT32_MAX;
    for (int i = 0; i < c->nob; ++i)
        if (c->ob[i].nb <= n) {
            int32_t e = c->ob[i].hi + (n - c->ob[i].nb) * c->ph;
            if (e < v) v = e;
        }
    return v == INT32_MAX ? slot_t(c, n) : v;
}

/* From polls, reports are given on a clock fixed when the first ones go: the
 * windows' best estimate then. It stays put while later windows refine the
 * estimate, unless it falls a third of a period outside them (a lost report,
 * a pad that restarted its clock, a period learned wrong): a steady offset
 * from the pad's own clock is only another tick phase, a wandering one is
 * not. From the pad's flag the windows are tight, and the clock is simply the
 * best fit: the reports' true times, on TI-OS's true ticks. */
static int32_t given_t(const PadClock *c, int n) { return c->pa + n * c->pp; }

static void check_clock(PadClock *c)
{
    const PcObs *o = &c->ob[c->nob - 1];
    int32_t tol = c->pp / 3;
    if (given_t(c, o->na) < o->lo - tol || given_t(c, o->nb) > o->hi + tol) {
        c->pa = c->a;
        c->pp = c->pfit;
        ++c->refits;
    }
}

/* lo, hi: the window the flag put this report in (it goes there, on the
 * clock if the window is wide); without the flag, INT32_MIN and INT32_MAX */
static void give(PadClock *c, int n, int32_t lo, int32_t hi, const PcRep *r, PcEmit emit, void *ctx)
{
    int32_t at = given_t(c, n);
    at = at < lo ? lo : at > hi ? hi : at;
    uint32_t t = c->base + (uint32_t)at;
    if ((int32_t)(t - c->adv) < 0) t = c->adv;          /* never before what has run */
    if ((int32_t)(t - c->last_t) < 0) t = c->last_t;
    c->last_t = t;
    c->adv = t;
    ++c->reports;
    emit(ctx, t, r);
}

static void release(PadClock *c, PcEmit emit, void *ctx)
{
    c->pa = c->a;
    c->pp = c->pfit;
    for (int i = 0; i < c->nq; ++i) give(c, c->q[i].n, c->q[i].lo, c->q[i].hi, &c->q[i].r, emit, ctx);
    c->nq = 0;
    c->hold = false;
}

static void put_in(PadClock *c, int n, int32_t lo, int32_t hi, const PcRep *r, PcEmit emit, void *ctx)
{
    c->last = n;
    if (c->hold && c->nq == PC_Q) release(c, emit, ctx);
    if (!c->hold) {
        give(c, n, lo, hi, r, emit, ctx);
        return;
    }
    c->q[c->nq].n = n;
    c->q[c->nq].lo = lo;
    c->q[c->nq].hi = hi;
    c->q[c->nq].r = *r;
    ++c->nq;
}

static void put(PadClock *c, int n, const PcRep *r, PcEmit emit, void *ctx) { put_in(c, n, INT32_MIN, INT32_MAX, r, emit, ctx); }

/* The first reports wait until the clock is known (to a millisecond, or as
 * well as the windows allow): TI-OS's first step comes 10 to 11 ticks after a
 * touch begins (more while the pointer is hidden), and nothing else happens
 * before it unless the touch ends. */
static void maybe_release(PadClock *c, int32_t now, PcEmit emit, void *ctx)
{
    if (!c->hold) return;
    /* with the flag: a first report seen at once, or the clock known to the pad's jitter */
    if (c->flagged && c->nq && c->q[0].hi - c->q[0].lo <= 100) release(c, emit, ctx);
    else if ((c->nob >= 2 && c->a_hi - c->a_lo <= (c->flagged ? 2 * JITTER + 100 : 1000)) || now >= c->a_hi + 95000 || c->nq >= PC_Q - 9)
        release(c, emit, ctx);
}

static PcRep resting(const PadClock *c)
{
    PcRep r = c->cur;
    r.contact = true;
    r.vx = r.vy = 0;
    return r;
}

/* The finger rests: every slot that has surely passed was an unchanged report. */
static void rest_until(PadClock *c, int32_t now, PcEmit emit, void *ctx)
{
    for (int k = 0; k < 64 && now >= latest(c, c->last + 1) + SLACK; ++k) {
        PcRep r = resting(c);
        put(c, c->last + 1, &r, emit, ctx);
    }
}

/* What a poll saw change came within [lo, hi]: a move (spread over several
 * slots when the polls were far apart) or the lift, possibly after unchanged
 * reports the polls could not see. Take the first slots that fit the clock.
 * Until the period is known, one slot per change and no unseen ones: a clock
 * of half the period, with every other report unchanged, would fit too. */
static void arrive(PadClock *c, int32_t plo, int32_t phi, const PcRep *to, bool lift, PcEmit emit, void *ctx)
{
    /* the flag's windows are tight: the clock fit allows for the pad's own
     * jitter around them, the report goes inside them */
    int32_t lo = c->flagged ? plo - JITTER : plo, hi = c->flagged ? phi + JITTER : phi;
    int na = c->last + 1, nb = na, r = 0;
    if (c->flagged)                         /* the flags showed no report in those slots */
        for (int k = 0; k < 64 && slot_t(c, na) + c->pfit / 2 < lo; ++k) ++na;
    if (!lift && c->learned)
        while (nb - na < 7 && slot_t(c, nb + 1) <= hi - c->pfit / 4) ++nb;
    bool ok = false;
    for (r = 0; r <= (c->learned && !c->flagged ? 2 : 0); ++r) {
        if (observe(c, na + r, nb + r, lo, hi)) ok = true;
        else if (nb > na && observe(c, na + r, na + r, lo, hi)) {
            nb = na;
            ok = true;
        }
        if (ok) break;
    }
    if (!ok) {
        r = 0;
        nb = na;
        observe_anyway(c, na, nb, lo, hi);
    }
    if (c->flagged) {
        c->pa = c->a;
        c->pp = c->pfit;
    } else if (!c->hold) check_clock(c);
    for (int i = 0; i < r; ++i) {
        PcRep q = resting(c);
        put(c, na + i, &q, emit, ctx);
    }
    na += r;
    nb += r;
    int k = nb - na + 1;
    PcRep from = c->cur;
    if (!lift && (to->x != from.x || to->y != from.y)) {
        int d = (to->x > from.x ? to->x - from.x : from.x - to->x) + (to->y > from.y ? to->y - from.y : from.y - to->y);
        ++c->moves;
        if (d >= 6 * k) ++c->big;
    }
    for (int i = 1; i <= k; ++i) {
        PcRep q = *to;
        if (lift) {
            q = from;
            q.contact = false;
            q.vx = q.vy = 0;
            q.prox = -1;
        } else {
            q.x = from.x + (to->x - from.x) * i / k;
            q.y = from.y + (to->y - from.y) * i / k;
            q.vx = to->vx * i / k - to->vx * (i - 1) / k;
            q.vy = to->vy * i / k - to->vy * (i - 1) / k;
        }
        if (c->flagged) put_in(c, na + i - 1, plo, phi, &q, emit, ctx);
        else put(c, na + i - 1, &q, emit, ctx);
    }
}

/* At the end of a long, steady stroke the windows pin the period down: if
 * the polls were close enough together to see every report, and the finger
 * moved far enough each time for every report to be a change (otherwise a
 * clock of twice the period would fit too). */
static void learn(PadClock *c)
{
    int span = c->nob ? c->ob[c->nob - 1].nb - c->ob[0].na : 0, close = 0;
    for (int i = 0; i < c->nob; ++i)
        if (c->ob[i].hi - c->ob[i].lo <= c->pfit * 4 / 5) ++close;
    if (c->nob >= 8 && span >= 12 && close * 4 >= c->nob * 3 && c->big >= 8 && c->big * 4 >= c->moves * 3 &&
        c->ph - c->pl <= 400 && c->pl >= P_MIN && c->ph <= P_MAX) {
        c->per = (uint32_t)(c->pl + c->ph) / 2u;
        c->learned = true;
    }
}

void pc_init(PadClock *c, uint32_t per_us, bool learned)
{
    memset(c, 0, sizeof *c);
    c->per = per_us >= P_MIN && per_us <= P_MAX ? per_us : 20000;
    c->learned = learned;
    c->pfit = c->pl = c->ph = (int32_t)c->per;
}

/* no looks for half a second (the pointer was TI-OS's meanwhile): that
 * touch ended for the pipeline when they stopped */
static void stale(PadClock *c, uint32_t now, PcEmit emit, void *ctx)
{
    if (!c->down || !c->have_prev || now - c->prev_p <= 500000u) return;
    PcRep q = c->cur;
    q.contact = false;
    q.vx = q.vy = 0;
    q.prox = -1;
    put(c, c->last + 1, &q, emit, ctx);
    c->down = false;
    release(c, emit, ctx);
}

/* a touch: its first report came in [lo, hi] (and within a period of hi, or
 * the pad would have reported again) */
static void touch_down(PadClock *c, uint32_t lo, uint32_t hi, uint32_t now, const PcRep *seen, PcEmit emit, void *ctx)
{
    if (hi - lo > c->per) lo = hi - c->per;
    if ((int32_t)(lo - c->adv) < 0) lo = (int32_t)(now - c->adv) >= 0 ? c->adv : now;
    c->down = c->hold = true;
    c->base = lo;
    c->nob = c->nq = 0;
    c->last = 0;
    c->refits = 0;
    c->moves = c->big = 0;
    int32_t j = c->flagged ? JITTER : 0;
    c->ob[c->nob++] = (PcObs){0, 0, -j, (int32_t)(hi - lo) + j};
    fit(c);
    c->cur = *seen;
    c->q[c->nq].n = 0;
    c->q[c->nq].lo = c->flagged ? 0 : INT32_MIN;
    c->q[c->nq].hi = c->flagged ? (int32_t)(hi - lo) : INT32_MAX;
    c->q[c->nq].r = *seen;
    ++c->nq;
    maybe_release(c, (int32_t)(now - c->base), emit, ctx);
}

static void lifted(PadClock *c, int32_t lo, int32_t hi, PcEmit emit, void *ctx)
{
    if (!c->flagged) rest_until(c, lo, emit, ctx);
    arrive(c, lo, hi, &c->cur, true, emit, ctx);
    c->down = false;
    learn(c);
    release(c, emit, ctx);
}

void pc_poll(PadClock *c, uint32_t t_ms, const PcRep *seen, PcEmit emit, void *ctx)
{
    /* A poll stamped t ms read the pad at some time in [t, t + 1) ms. What it
     * saw first came after the previous poll began and before this one ended. */
    uint32_t now = t_ms * 1000u, end = now + 999u;
    c->flagged = false;
    stale(c, now, emit, ctx);
    uint32_t prev = c->have_prev ? c->prev_p : now - c->per;
    c->have_prev = true;
    c->prev_p = now;
    if (!c->down) {
        if (seen->contact) touch_down(c, prev, end, now, seen, emit, ctx);
        return;
    }
    int32_t lo = (int32_t)(prev - c->base), hi = (int32_t)(end - c->base), at = (int32_t)(now - c->base);
    if (!seen->contact) {
        lifted(c, lo, hi, emit, ctx);
        return;
    }
    if (seen->x != c->cur.x || seen->y != c->cur.y) {
        rest_until(c, lo, emit, ctx);
        arrive(c, lo, hi, seen, false, emit, ctx);
        c->cur = *seen;
    } else {
        if (seen->prox > 0) c->cur.prox = seen->prox;
        rest_until(c, at, emit, ctx);
    }
    maybe_release(c, at, emit, ctx);
}

void pc_quiet(PadClock *c, uint32_t now_us, PcEmit emit, void *ctx)
{
    stale(c, now_us, emit, ctx);
    c->have_prev = true;
    c->prev_p = now_us;
}

void pc_report(PadClock *c, uint32_t lo_us, uint32_t hi_us, const PcRep *seen, PcEmit emit, void *ctx)
{
    c->flagged = true;
    stale(c, hi_us, emit, ctx);
    if (!c->have_prev || (int32_t)(lo_us - c->prev_p) < 0) lo_us = c->have_prev ? c->prev_p : hi_us - c->per;
    c->have_prev = true;
    c->prev_p = hi_us;
    if (!c->down) {
        if (seen->contact) touch_down(c, lo_us, hi_us, hi_us, seen, emit, ctx);
        return;
    }
    int32_t lo = (int32_t)(lo_us - c->base), hi = (int32_t)(hi_us - c->base);
    if (!seen->contact) {
        lifted(c, lo, hi, emit, ctx);
        return;
    }
    /* a move, or the finger resting (the same position reported again) */
    arrive(c, lo, hi, seen, false, emit, ctx);
    if (seen->prox > 0) c->cur.prox = seen->prox;
    c->cur.x = seen->x;
    c->cur.y = seen->y;
    maybe_release(c, hi, emit, ctx);
}

uint32_t pc_settled(const PadClock *c, uint32_t now)
{
    /* No finger at the last look, or the flag on: whatever report is still to
     * come goes after the last look (that found the flag clear). */
    if (!c->down || (c->flagged && !c->hold)) return c->have_prev && (int32_t)(c->prev_p - now) < 0 ? c->prev_p : now;
    /* from polls: not past the next slot of the clock (or, holding, the first) */
    uint32_t next = c->base + (uint32_t)((c->hold ? c->a_lo : given_t(c, c->last + 1)) - 1);
    return (int32_t)(next - now) < 0 ? next : now;
}

void pc_ran(PadClock *c, uint32_t t_us)
{
    if ((int32_t)(t_us - c->adv) > 0) c->adv = t_us;
}
