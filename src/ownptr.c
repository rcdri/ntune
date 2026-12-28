#include "ownptr.h"
#include "hw.h"
#include "osptr.h"
#include "padclock.h"
#include "tipad.h"
#include <os.h>
#include <libndls.h>
#include <stdio.h>

/* The keypad controller latches the touchpad's interrupt line for every report
 * (bit 11 of its GPIO interrupt status) until it is cleared; TI-OS's driver
 * reads the pad when it sees it. TI-OS is stopped here, so nTune watches the
 * flag itself: each report comes with the time it arrived. Only if the pad's
 * data keeps changing while the flag never shows does nTune poll the pad. */
#define KPC_GPIO_EN  0x900E0040u
#define KPC_GPIO_INT 0x900E0044u
#define KPC_TOUCHPAD 0x800u

static TiPad tpad;
static PadClock pclk;
static bool synaptics;
static struct {
    bool pressed, press_seen;        /* pad clicked (now / since the last frame) */
    int arrow, press_arrow;          /* Ndless tpad arrow of that click */
    uint32_t last_poll, polls, reports;
    int prox;                        /* last proximity seen while touched */
    uint32_t clear_us;               /* last look that found the flag clear */
    uint32_t flagged, unflagged;     /* reports it showed; changes of the pad without it */
    bool ufc;                        /* the last change counted without it */
    int ufx, ufy;
    uint32_t scan_us;                /* last read of the pad */
    uint32_t flag_ms;                /* last report it showed */
} ts;

void ownptr_start(void)
{
    touchpad_info_t *info = touchpad_getinfo();
    int s = osptr_speed_setting();
    tipad_init(&tpad, info ? info->width : 0, info ? info->height : 0, s < 0 ? 2 : s);
    synaptics = osptr_pad_type() == 1;
    tipad_pad(&tpad, synaptics);
    tpad.tap_click = osptr_tap_setting() > 0;
    tipad_grid(&tpad, hw_us());
    pc_init(&pclk, 20000u, false);
    tipad_sleep(&tpad);
}

static void report(void *ctx, uint32_t t_us, const PcRep *r)
{
    (void)ctx;
    if (synaptics) tipad_report_raw_us(&tpad, t_us, r->x, r->y, r->contact, r->vx, r->vy, r->vx || r->vy, r->prox);
    else tipad_report_us(&tpad, t_us, r->x, r->y, r->contact);
    ++ts.reports;
}

/* TI-OS's timers, as far as they may go: never past a report that may still
 * come before that time (padclock). */
static void run_timers(void)
{
    uint32_t to = pc_settled(&pclk, hw_us());
    tipad_advance_us(&tpad, to);
    pc_ran(&pclk, to);
}

static bool flags_usable(void)
{
    return (ts.flagged > 0 || ts.unflagged < 4) && (R32(KPC_GPIO_EN) & KPC_TOUCHPAD);
}

void ownptr_poll(bool force)
{
    uint32_t t = hw_ms(), us = hw_us();
    /* TI-OS's driver keeps the flag's enable off from its interrupt until it has
     * read the pad: turn it back on if TI-OS was stopped in between */
    if (!(R32(KPC_GPIO_EN) & KPC_TOUCHPAD)) R32(KPC_GPIO_EN) = R32(KPC_GPIO_EN) | KPC_TOUCHPAD;
    if ((int32_t)(us - tpad.grid_ref) > 600000000) tpad.grid_ref += 1828u * TIPAD_TICKS32_US;   /* 58496 ticks */
    bool flags = flags_usable(), flag = flags && (R32(KPC_GPIO_INT) & KPC_TOUCHPAD);
    if (flags && !flag) {
        ts.clear_us = us;
        pc_quiet(&pclk, us, report, NULL);
    }
    if (!flag && t - ts.last_poll < (flags ? 50u : force ? 0u : pclk.down ? 3u : 6u)) {
        run_timers();
        return;
    }
    touchpad_report_t r;
    uint32_t r0 = hw_us(), hi_us = us;
    bool ok = touchpad_scan(&r) == 0;
    uint32_t read_us = hw_us() - r0;
    if (ok && flags && !flag && (R32(KPC_GPIO_INT) & KPC_TOUCHPAD)) {
        /* a report came while the pad was being read: read it again, as that report */
        hi_us = r0 = hw_us();
        flag = true;
        ok = touchpad_scan(&r) == 0;
        read_us = hw_us() - r0;
    }
    if (read_us > 4000u) read_us = 4000u;           /* TI-OS's pipeline has a report once it is read */
    uint32_t lo_us = flag ? ts.clear_us : ts.scan_us;
    ts.scan_us = hw_us();
    if (flag) {
        R32(KPC_GPIO_INT) = KPC_TOUCHPAD;
        ts.clear_us = ts.scan_us;
    }
    ts.last_poll = t;
    if (!ok) return;
    ++ts.polls;
    ts.pressed = r.pressed != 0;
    ts.arrow = r.pressed ? r.arrow : 0;
    if (ts.pressed && !ts.press_seen) { ts.press_seen = true; ts.press_arrow = ts.arrow; }
    bool contact = r.contact || r.pressed;
    if (contact && synaptics && r.proximity > 0) ts.prox = r.proximity;
    PcRep p = {r.x, r.y, contact, synaptics ? (int8_t)r.x_velocity : 0, synaptics ? (int8_t)r.y_velocity : 0, contact ? ts.prox : -1};
    if (flag) {
        ++ts.flagged;
        ts.flag_ms = t;
        pc_report(&pclk, lo_us + read_us, hi_us + read_us, &p, report, NULL);
    } else if (!flags) pc_poll(&pclk, t, &p, report, NULL);
    else if ((contact != pclk.down || (contact && (r.x != pclk.cur.x || r.y != pclk.cur.y))) &&
             (contact != ts.ufc || r.x != ts.ufx || r.y != ts.ufy)) {
        ++ts.unflagged;                             /* the pad changed without its flag */
        ts.ufc = contact;
        ts.ufx = r.x;
        ts.ufy = r.y;
    }
    run_timers();
}

bool ownptr_take(int *dx, int *dy, int *taps) { return tipad_take(&tpad, dx, dy, taps); }
bool ownptr_shown(void) { return tipad_awake(&tpad); }
bool ownptr_touching(void) { return tpad.c4; }
void ownptr_wake(void) { tipad_wake(&tpad, hw_ms()); }
bool ownptr_pressed(void) { return ts.pressed || ts.press_seen; }
bool ownptr_pressed_at(int arrow)
{
    return (ts.pressed && ts.arrow == arrow) || (ts.press_seen && ts.press_arrow == arrow);
}
void ownptr_presses_done(void) { ts.press_seen = false; }

/* Wait for the next tick, as libndls idle() does; with a finger on the pad
 * watch its flag meanwhile, so that each report is seen as it comes. */
void ownptr_idle(void)
{
    bool flags = flags_usable();
    if (flags ? pclk.down || hw_ms() - ts.flag_ms < 250u : pclk.down) {
        uint32_t from = hw_us(), read = from;
        for (uint32_t u; (u = hw_us()) - from < 8000u;)
            if (flags ? (R32(KPC_GPIO_INT) & KPC_TOUCHPAD) != 0 : u - read >= 1000u) {
                read = u;
                ownptr_poll(true);
            }
        return;
    }
    idle();
}

void ownptr_describe(char *b, unsigned n)
{
    static const char *const names[5] = {"Slow", "Slow (2)", "Normal", "Fast (4)", "Fast"};
    snprintf(b, n, "nTune's own (TI-OS is stopped), speed %s\nPad every %u.%u ms, %s; %lu reads, %lu reports, %lu moves\n",
             names[tpad.speed], (unsigned)(pclk.per / 1000u), (unsigned)(pclk.per % 1000u / 100u),
             ts.flagged ? "seen by its flag" : "polled", (unsigned long)ts.polls, (unsigned long)ts.reports,
             (unsigned long)tpad.sends);
}
