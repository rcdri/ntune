/* TI-OS's touchpad pointer, reproduced step for step (see tipad.h).
 * Every rule below names the OS 6.4.0.74 code it copies, quirks included
 * (TI-OS divides by zero in one corner case and gets +-1 pixel out of it).
 * Kept free of Ndless headers so the same file is checked on a PC against
 * traces of the real TI-OS pointer recorded in the emulator. */
#include "tipad.h"
#include <string.h>

/* TI-OS's tick: its timer counts 336 cycles of the 32768 Hz clock, so a tick
 * is 10253.90625 us; tick k of a grid is at ref + floor(k * 328125 / 32) us */
#define TICK_US TIPAD_TICK_US
#define TICK_US32 328125
#define ZONE_NONE 0xFF                  /* TI-OS's "no zone" */

/* SendMouse's tables (OS: 64-byte entries; the pad's driver hands TI-OS its
 * own set, *0x11439cb0): speed bands by how far the finger went in one
 * period, gains and divisors per band. TI-OS ships five presets per pad;
 * Handheld Setup offers 0 (Slow), 2 (Normal), 4 (Fast). */
typedef struct { int16_t thr[5], gain[5][5], div[5][5]; } Bands;
static const Bands BANDS[2] = {
    /* CapTIvate (touchpad_ticaptivate.c, 0x10c4e2e8) */
    {{60, 30, 14, 4, 1},
     {{50, 40, 20, 10, 5}, {50, 40, 20, 10, 5}, {50, 40, 20, 10, 5}, {50, 40, 20, 10, 5}, {50, 40, 20, 10, 5}},
     {{40, 40, 40, 40, 40}, {32, 32, 32, 32, 32}, {21, 21, 21, 25, 25}, {18, 18, 18, 18, 20}, {15, 15, 15, 20, 20}}},
    /* Synaptics (tpd_sensor.c, 0x10c4e4c0) */
    {{11, 9, 7, 4, 1},
     {{140, 110, 150, 110, 90}, {17, 7, 11, 4, 1}, {370, 350, 140, 20, 130}, {3, 25, 2, 15, 6}, {270, 230, 390, 130, 90}},
     {{50, 50, 100, 100, 100}, {10, 5, 10, 5, 2}, {100, 100, 50, 10, 100}, {1, 10, 1, 10, 5}, {50, 50, 100, 50, 50}}},
};
/* the arrow areas along the pad's edges, in percent of the pad (both edges
 * together) that the driver gives TI-OS (+0x558, +0x55c) */
static const int16_t ZONE_PCT[2][2] = {{50, 47}, {65, 52}};
/* ticks without a touch before the pointer hides (OS: table at 0x10c53d70) */
static const int16_t IDLE_TICKS[5] = {800, 800, 600, 400, 400};

void tipad_speed(TiPad *p, int s)
{
    if (s < 0 || s > 4) s = 2;
    const Bands *b = &BANDS[p->synaptics ? 1 : 0];
    p->nlev = 5;
    for (int i = 0; i < 5; ++i) {
        p->thr[i] = b->thr[i];
        p->gain[i] = b->gain[s][i];
        p->div[i] = b->div[s][i];
    }
    p->idle_ticks = IDLE_TICKS[s];
    p->speed = s;
}

void tipad_pad(TiPad *p, bool synaptics)
{
    p->synaptics = synaptics;
    /* state +0x4c..+0x70: the arrow areas' inner edges, and the corners'
     * diagonal as a slope (y1 * 1000 / x1) */
    p->zx1 = p->padw * ZONE_PCT[synaptics][0] / 200;
    p->zx2 = p->padw - p->zx1;
    p->zy1 = p->padh * ZONE_PCT[synaptics][1] / 200;
    p->zy2 = p->padh - p->zy1;
    p->zslope = p->zx1 > 0 ? p->zy1 * 1000 / p->zx1 : 0;
    tipad_speed(p, p->speed);
}

void tipad_init(TiPad *p, int padw, int padh, int speed)
{
    memset(p, 0, sizeof *p);
    if (padw <= 0) padw = 2328;
    if (padh <= 0) padh = 1691;
    p->padw = padw;
    p->padh = padh;
    p->speed = speed;
    p->divx = padw * 1000 / 320;         /* state +68 / +72 */
    p->divy = padh * 1000 / 240;
    p->first_ticks = 11;                 /* touch parameters 9, 7, 6 */
    p->period_ticks = 6;
    p->lift_ticks = 4;
    p->sleep_extra = 12;                 /* the first send waits 12 ticks more while asleep */
    p->rev_thr = 5;                      /* parameter 8 */
    p->wake_d = 8;                       /* wake level 1 (parameter 12): 8, 4, 2 */
    p->wake_reports = 4;
    p->wake_moves = 2;
    p->prox = 30;                        /* what the CapTIvate driver reports for a finger */
    p->tick_phase = -1;
    p->nx = p->ny = p->ox = p->oy = p->x0 = p->y0 = -1;
    p->zcur = 0;                         /* +0x560, +0x548 as TI-OS starts */
    p->zmem = ZONE_NONE;
    p->zslot = 8;
    tipad_pad(p, false);
}

/* __aeabi_idiv as TI-OS links it (0x104f792c): x / 0 saturates instead of trapping */
static int32_t os_div(int32_t a, int32_t b)
{
    if (b == 0) return a > 0 ? INT32_MAX : a < 0 ? INT32_MIN : 0;
    if (a == INT32_MIN && b == -1) return INT32_MIN;
    return a / b;
}

/* index lookup 0x1001eaa4: first band whose threshold v reaches */
static int band(const TiPad *p, int v)
{
    if (p->nlev <= 0) return 0;
    if (v >= p->thr[0]) return 0;
    for (int i = 1; i < p->nlev; ++i)
        if (p->thr[i] <= v) return i;
    return p->nlev - 1;
}

/* SendMouse 0x1001e02c: one pointer step from what was gathered (x right, y down) */
static void send(TiPad *p, int sx, int sy)
{
    int ax = sx < 0 ? -sx : sx, ay = sy < 0 ? -sy : sy;
    int ix = band(p, ax * 1000 / p->divx), iy = band(p, ay * 1000 / p->divy);
    int gx = p->gain[ix], gy = p->gain[iy], mx, my;
    if (p->prox <= 50) { mx = gx; my = gy + gy / 15; }
    else if (p->prox <= 80) { mx = gx + gx / 15; my = gy + gy / 11; }
    else if (p->prox <= 105) { mx = gx + gx / 7; my = gy + gy / 4; }
    else { mx = gx + gx / 5; my = gy + gy / 3; }
    int32_t tx = os_div((int32_t)((uint32_t)mx * (uint32_t)os_div(sx, p->n)), p->div[ix]);
    int32_t ty = os_div((int32_t)((uint32_t)my * (uint32_t)os_div(sy, p->n)), p->div[iy]);
    if (tx == 0 && sx) tx = sx < 0 ? -1 : 1;           /* never less than a pixel */
    if (ty == 0 && sy) ty = sy < 0 ? -1 : 1;
    p->n = 0;
    /* a touch that began in the middle and stays there ignores 1-2 unit wobbles */
    if (p->mid_flag && ax <= 2 && ay <= 2) return;
    p->outx += (int)tx;
    p->outy += (int)ty;
    ++p->sends;
}

/* tick k of the grid at ref (k may be negative) */
static int32_t tick_off(int32_t k) { return (int32_t)(((int64_t)k * TICK_US32) >> 5); }

/* NU_Reset_Timer(initial = ticks): it expires on the ticks-th tick interrupt
 * after the call, i.e. between ticks - 1 and ticks tick lengths later. On a
 * tick grid (TI-OS's own, or a given phase when replaying a recorded trace)
 * that is exact; without one, the average. */
static uint32_t after_ticks(const TiPad *p, uint32_t t, int ticks)
{
    if (p->grid || p->tick_phase >= 0) {
        /* the first tick strictly after t, then ticks - 1 more (t within half
         * an hour of ref) */
        uint32_t ref = p->grid ? p->grid_ref : (uint32_t)p->tick_phase;
        int32_t d = (int32_t)(t - ref);
        int32_t k = (int32_t)(((int64_t)d << 5) / TICK_US32);
        while (tick_off(k) > d) --k;
        while (tick_off(k + 1) <= d) ++k;
        return ref + (uint32_t)tick_off(k + ticks);
    }
    return t + (uint32_t)(((int64_t)ticks * TICK_US32) >> 5) - TICK_US / 2;
}

void tipad_grid(TiPad *p, uint32_t tick_us)
{
    p->grid = true;
    p->grid_ref = tick_us;
}

static void start_timer(TiPad *p, uint32_t t, int ticks)
{
    p->timer_on = true;
    p->timer_due = after_ticks(p, t, ticks);
}

/* the mouse timer's work (0x1001e3a4): send what was gathered */
static void flush(TiPad *p)
{
    if (!p->awake) return;
    int sx = p->accx, sy = -p->accy;
    if (!sx && !sy) return;
    p->accx = p->accy = 0;
    send(p, sx, sy);
}

/* 0x1001c588: a sharp turn sends what was gathered before the turn at once */
static void turn(TiPad *p, uint32_t t)
{
    if (!p->dx && !p->dy) return;
    int c, pv;
    if ((p->pdx ^ p->dx) < 0) { c = p->dx; pv = p->pdx; }
    else if ((p->pdy ^ p->dy) < 0) { c = p->dy; pv = p->pdy; }
    else return;
    int ac = c < 0 ? -c : c, ap = pv < 0 ? -pv : pv;
    int diff = ac > ap ? ac - ap : ap - ac;
    if (diff <= p->rev_thr) return;
    int sx = p->accx, sy = -p->accy;
    if (!sx && !sy) return;
    p->accx = (int16_t)p->dx;            /* the OS restarts the sum at this report... */
    p->accy = (int16_t)p->dy;
    start_timer(p, t, p->first_ticks);
    send(p, sx, sy);
    /* ...and then adds it again (sample()), as TI-OS does */
}

/* 0x1001d614: which part of the pad a point is in. 8 is the middle, 0/2/4/6
 * the top/right/bottom/left edges (the arrow areas), split diagonally in the
 * corners. Bounds from tipad_pad (CapTIvate: 582/1746 of 2328, 397/1294 of
 * 1691, slope 682). ZONE_NONE for no position. */
static int zone(const TiPad *p, int x, int y)
{
    if (x < 0 || y < 0 || x > p->padw || y > p->padh) return ZONE_NONE;
    int x1 = p->zx1, x2 = p->zx2, y1 = p->zy1, y2 = p->zy2, k = p->zslope;
    int col = x < x1 ? 6 : x > x2 ? 2 : 8;
    if (y < y1) {
        if (col == 8) return 4;
        if (col == 6) return x > 0 && y * 1000 / x <= k ? 4 : 6;
        return p->padw - x > 0 && y * 1000 / (p->padw - x) <= k ? 4 : 2;
    }
    if (y <= y2) return col;
    if (col == 8) return 0;
    int h = p->padh - y;
    if (col == 6) return x > 0 && h * 1000 / x < k ? 0 : 6;
    return p->padw - x > 0 && h * 1000 / (p->padw - x) <= k ? 0 : 2;
}

/* zone() called with an output (0x1001d614): a position TI-OS holds as unset
 * (-1, or 0,0) gives the zone it remembers (+0x548), and when that is unset
 * too the output keeps what it held (here: dflt) */
static int zone_or_kept(const TiPad *p, int x, int y, int dflt)
{
    bool valid = x >= 0 && y >= 0 && (x || y) && x <= p->padw && y <= p->padh;
    if (valid) return zone(p, x, y);
    return p->zmem != ZONE_NONE ? p->zmem : dflt;
}

/* 0x1001d128 (a touch's second report) and 0x1001d3e8 (later reports, while
 * the touch has stayed in the middle): the zone of this report (+0x560)
 * becomes the one remembered for the end of the stroke (+0x548). So the
 * memory follows the finger until it first leaves the middle, and keeps that
 * zone afterwards. */
static void track_zone(TiPad *p, bool second)
{
    p->zcur = zone_or_kept(p, p->nx, p->ny, p->zcur);
    p->zmem = ZONE_NONE;
    if (second) p->mid_flag = p->zcur == 8;
    else if (p->zcur != 8) p->mid_flag = false;
    if (p->zcur != ZONE_NONE) p->zmem = p->zcur;
}

/* TOUCH_T (0x1001e434): 4 ticks without a report. A short touch (2 to 9
 * reports) that ends in the part of the pad it began in is a tap: what it
 * gathered is not sent, and in the middle it clicks if tapping is enabled.
 * Anything else sends its remainder. Then the stroke is forgotten. */
static void end_of_stroke(TiPad *p)
{
    p->lift_on = false;
    p->timer_on = false;
    bool tap = p->reports > 1 && p->reports < 10;
    /* Where it began: without a recorded start (what is left of a resting
     * touch, after an earlier end of stroke) the remembered zone; when that is
     * unset too, TI-OS compares a stack slot it never set ([sp+12]), modelled
     * as keeping the last start zone (the middle at first). Where it ended:
     * the output slot starts as 0xFF. */
    int z0 = zone_or_kept(p, p->x0, p->y0, p->zslot), z1 = zone_or_kept(p, p->ox, p->oy, ZONE_NONE);
    p->zslot = z0;
    if (tap && z0 == z1) {
        if (z1 == 8 && p->tap_click && p->awake) ++p->clicks;
    } else flush(p);
    p->reports = 0;
    p->moves = 0;
    p->n = 0;
    p->nx = p->ny = p->ox = p->oy = p->x0 = p->y0 = -1;
    p->zmem = ZONE_NONE;                 /* 0x1001e550 */
}

static void wake(TiPad *p, uint32_t t)
{
    p->awake = true;
    p->idle_due = after_ticks(p, t, p->idle_ticks);
}

void tipad_advance_us(TiPad *p, uint32_t t)
{
    for (int guard = 0; guard < 64; ++guard) {
        /* the earliest due timer first */
        int which = 0;
        uint32_t due = 0;
        if (p->timer_on && (int32_t)(t - p->timer_due) >= 0) { which = 1; due = p->timer_due; }
        if (p->lift_on && (int32_t)(t - p->lift_due) >= 0 && (!which || (int32_t)(p->lift_due - due) < 0)) {
            which = 2;
            due = p->lift_due;
        }
        if (which == 1) {
            flush(p);
            /* the mouse timer runs again period_ticks ticks later */
            p->timer_due = p->grid || p->tick_phase >= 0 ? after_ticks(p, p->timer_due, p->period_ticks)
                                                          : p->timer_due + (uint32_t)(((int64_t)p->period_ticks * TICK_US32) >> 5);
        } else if (which == 2) end_of_stroke(p);
        else break;
    }
    if (p->timer_on && (int32_t)(t - p->timer_due) >= 0) p->timer_due = t;   /* long stall: do not replay */
    if (p->awake && (int32_t)(t - p->idle_due) >= 0) p->awake = false;      /* 0x1001e000 */
}

void tipad_advance(TiPad *p, uint32_t ms) { tipad_advance_us(p, ms * 1000u); }

uint32_t tipad_next_tick(const TiPad *p, uint32_t us) { return after_ticks(p, us, 1); }

void tipad_wake(TiPad *p, uint32_t ms) { wake(p, ms * 1000u); }

void tipad_wake_until(TiPad *p, uint32_t due_us)
{
    p->awake = true;
    p->idle_due = due_us;
}

void tipad_sleep(TiPad *p)
{
    p->awake = false;
    p->accx = p->accy = 0;
}

static int half_step(int d)
{
    /* the CapTIvate driver's (delta << 15) >> 16 on 16 bits: floor(delta / 2) */
    int r = d >= 0 ? d / 2 : -((-d + 1) / 2);
    return r > 127 ? 127 : r < -128 ? -128 : r;
}

/* the HISR's sample work, 0x1001cb84 to 0x1001d22c */
static void sample(TiPad *p, uint32_t t, int rx, int ry, bool moved)
{
    if (p->nx != p->ox || p->ny != p->oy) {
        p->pdx = p->dx;
        p->pdy = p->dy;
        p->dx = moved ? rx : 0;                 /* driver: steps of 1 or less are jitter */
        p->dy = moved ? ry : 0;
        if (p->awake) {
            turn(p, t);
            ++p->n;
        } else {
            int w = p->wake_d;
            if (p->dx > w || p->dx < -w || p->dy > w || p->dy < -w) ++p->moves;
            p->dx = p->dy = 0;                   /* asleep: nothing is gathered */
        }
        p->accx = (int16_t)(p->accx + p->dx);
        p->accy = (int16_t)(p->accy + p->dy);
        if (!p->timer_on) start_timer(p, t, p->first_ticks + (p->awake ? 0 : p->sleep_extra));
    }
    ++p->reports;
    p->ox = p->nx;
    p->oy = p->ny;
    if (!p->awake && p->wake_reports >= 0 && p->reports > p->wake_reports && p->moves > p->wake_moves) wake(p, t);
}

void tipad_report_us(TiPad *p, uint32_t us, int x, int y, bool contact)
{
    /* CapTIvate driver (0x100028fc): a step from the last position it read,
     * while touched; the controller says touched (proximity 30) or not (0) */
    int rx = 0, ry = 0;
    if (contact) {
        rx = half_step(x - p->drv_x);
        ry = half_step(y - p->drv_y);
        p->drv_x = x;
        p->drv_y = y;
    }
    bool moved = rx > 1 || rx < -1 || ry > 1 || ry < -1;
    tipad_report_raw_us(p, us, x, y, contact, rx, ry, moved, contact ? 30 : 0);
}

void tipad_report(TiPad *p, uint32_t ms, int x, int y, bool contact) { tipad_report_us(p, ms * 1000u, x, y, contact); }

void tipad_report_raw(TiPad *p, uint32_t ms, int x, int y, bool contact, int rx, int ry, bool moved, int prox)
{
    tipad_report_raw_us(p, ms * 1000u, x, y, contact, rx, ry, moved, prox);
}

void tipad_report_raw_us(TiPad *p, uint32_t t, int x, int y, bool contact, int rx, int ry, bool moved, int prox)
{
    tipad_advance_us(p, t);
    /* the step bytes TI-OS keeps (+0x538/+0x539) */
    rx = rx > 127 ? 127 : rx < -128 ? -128 : rx;
    ry = ry > 127 ? 127 : ry < -128 ? -128 : ry;
    /* 0x1001c85c: each new report's proximity is kept for SendMouse's gain */
    if (prox >= 0) p->prox = prox;
    /* this report's position: a lift report repeats the last one (0x1001c820) */
    if (contact && x >= 0 && y >= 0 && x <= p->padw && y <= p->padh) {
        p->nx = x;
        p->ny = y;
    } else {
        p->nx = p->ox;
        p->ny = p->oy;
    }
    bool c4 = p->c4, c8 = p->c8;
    if (!c4 && !c8) {
        /* 0x1001d070: the first report of a touch only says where it began */
        p->x0 = p->ox = p->nx;
        p->y0 = p->oy = p->ny;
        p->accx = p->accy = 0;
        p->moves = 0;
    } else if (c4) {
        if (!c8) {
            p->moves = 0;                                    /* 0x1001d128: second report */
            track_zone(p, true);
        } else if (p->mid_flag) track_zone(p, false);       /* 0x1001d3e8 */
        sample(p, t, rx, ry, moved);
    }
    /* 0x1001ce48: contact bookkeeping and the stroke's timers */
    p->c8 = c4;
    p->c4 = contact;
    if (c4 && !contact) {
        /* lifted (0x1001d104, 0x1001cf48): the period timer stops; TOUCH_T
         * finishes the stroke 4 ticks later */
        p->mid_flag = false;
        p->nx = p->ny = -1;
        p->timer_on = false;
        if (p->reports) {
            p->lift_on = true;
            p->lift_due = after_ticks(p, t, p->lift_ticks);
        } else p->lift_on = false;
    } else if (contact) {
        if (!c4 || !p->timer_on) {
            /* 0x1001cea4: a stroke (re)starts: clear the sums, start the period timer */
            p->n = 0;
            p->dx = p->dy = p->pdx = p->pdy = 0;
            p->accx = p->accy = 0;
            if (!p->timer_on) start_timer(p, t, p->first_ticks + (p->awake ? 0 : p->sleep_extra));
        }
        if (p->awake) p->idle_due = after_ticks(p, t, p->idle_ticks);
        /* 0x1001cec4: TOUCH_T is re-armed with every report, but the HISR only
         * stops it first (0x1001cfc0) when the previous report was a touch;
         * NU_Reset_Timer on a running timer does nothing, so a touch that comes
         * back within 4 ticks of a lift still gets the lift's end of stroke. */
        if (c4 || !p->lift_on) {
            p->lift_on = true;
            p->lift_due = after_ticks(p, t, p->lift_ticks);
        }
    }
}

bool tipad_take(TiPad *p, int *dx, int *dy, int *taps)
{
    *dx = p->outx;
    *dy = p->outy;
    if (taps) *taps = p->clicks;
    bool any = p->outx || p->outy || p->clicks;
    p->outx = p->outy = p->clicks = 0;
    return any;
}
