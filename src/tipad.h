/* TI-OS's touchpad pointer, reproduced.
 *
 * On OS 6.4 the pointer is not moved by finger position directly. Reverse
 * engineering TOUCHPAD_Interrupts.c (touch HISR 0x1001cadc, mouse timer
 * 0x1001e3a4, SendMouse 0x1001e02c, end of stroke 0x1001e434) and the two
 * touchpad drivers (CapTIvate 0x10002900, Synaptics 0x100035a4) gives this
 * pipeline, which this module copies step for step so that nTune's pointer
 * moves exactly as far, as fast and as late as TI-OS's (checked report by
 * report against TI-OS's own pointer in the emulator: tools/tipad_check):
 *
 *  1. Every touchpad report, the driver turns it into a relative step per
 *     axis (clamped to -128..127): CapTIvate d = floor(delta / 2), where steps
 *     with neither axis over 1 count as no movement (jitter); Synaptics the
 *     pad's own velocity registers, with its proximity raising the gain.
 *  2. Steps are added up; a timer fires 11 ticks after the finger lands and
 *     then every 6 ticks (one tick = 10.26 ms), so the pointer moves in steps
 *     about 16 times a second.
 *  3. Each step picks a gain from how far the finger went in that period (five
 *     bands, scaled by Handheld Setup > Pointer Speed: Slow, Normal or Fast) and
 *     applies it to the *average* report step, never less than one pixel. A
 *     sharp change of direction sends what was gathered at once.
 *  4. When reports stop for 4 ticks (finger lifted or resting) the stroke ends:
 *     what is left is sent, except after a short touch (2 to 9 reports) that
 *     ends in the part of the pad it began in: that is a tap, its movement is
 *     dropped, and in the middle it clicks if "Enable tapping to click" is on.
 *  5. A hidden pointer wakes only for a deliberate stroke (more than four
 *     reports, more than two of them moving over 8 units); it hides again after
 *     800/600/400 ticks without a touch (8.2 / 6.2 / 4.1 s for Slow/Normal/Fast).
 *
 * Coordinates: pad units (x right, y up, as the touchpad reports them) in;
 * screen pixels (x right, y down) out. Times in milliseconds. */
#pragma once

#define TIPAD_TICK_US 10254            /* one Nucleus tick, rounded: exactly 336 / 32768 s = 10253.90625 us */
#define TIPAD_TICKS32_US 328125        /* 32 ticks, in us exactly */
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    /* tuning: TI-OS's tables (see tipad_speed) */
    int nlev, thr[5], gain[5], div[5];
    int divx, divy;                  /* pad width * 1000 / 320, height * 1000 / 240 */
    int first_ticks, period_ticks, lift_ticks, idle_ticks, sleep_extra;
    int rev_thr;                     /* direction change that flushes (5) */
    int wake_d, wake_reports, wake_moves;   /* 8, 4, 2; wake_reports < 0: never asleep */
    int prox;                        /* proximity of the latest report (+0x53b): 30 on CapTIvate */
    bool tap_click;                  /* TI-OS "Enable tapping to click" */
    int tick_phase;                  /* <0: average timing; else TI-OS's tick grid (us) */
    bool grid;                       /* ticks at grid_ref + k * 10253.90625 us (tipad_grid) */
    uint32_t grid_ref;
    int padw, padh;
    bool synaptics;                  /* pad type (tipad_pad): its driver's tables and arrow areas */
    int speed;                       /* 0..4 */
    int zx1, zx2, zy1, zy2, zslope;  /* arrow areas' inner edges, corner diagonal (state +0x4c..) */
    /* driver: last position it read */
    int drv_x, drv_y;
    /* TI-OS app state (OS offsets in the touch state block 0x1144dcb8) */
    bool c4, c8;                     /* contact at the last two reports (+4, +8) */
    int nx, ny, ox, oy;              /* this and the last report position (+184, +188); -1 = none */
    int x0, y0;                      /* where the touch began (+180) */
    bool mid_flag;                   /* touch began in the middle (+0x564) */
    int zcur, zmem;                  /* this report's zone (+0x560), the one remembered (+0x548) */
    int zslot;                       /* end of stroke's unset stack slot (see end_of_stroke) */
    int dx, dy, pdx, pdy;            /* this and the previous step (+192, +196) */
    int16_t accx, accy;              /* gathered steps (+200) */
    int n;                           /* moving reports since the last send (+40) */
    int reports;                     /* reports in this stroke (+36) */
    int moves;                       /* asleep: reports moving more than wake_d (+44) */
    bool awake;                      /* pointer shown (0x1140a698) */
    bool timer_on, lift_on;          /* TOUCH_M (+12) and TOUCH_T */
    uint32_t timer_due, lift_due, idle_due;   /* in microseconds (wraps after 71 minutes) */
    /* output, taken by tipad_take */
    int outx, outy, clicks;
    uint32_t sends;
} TiPad;

/* TI-OS's speed presets: 0 Slow, 2 Normal, 4 Fast (1 and 3 exist in the OS too).
 * tipad_init sets up a CapTIvate pad; tipad_pad(p, true) switches to the
 * Synaptics pad (its driver gives TI-OS other speed tables and arrow areas). */
void tipad_init(TiPad *p, int padw, int padh, int speed);
void tipad_speed(TiPad *p, int speed);
void tipad_pad(TiPad *p, bool synaptics);
/* Run the timers on a tick grid: a tick at tick_us (ms * 1000 timeline), the
 * others every 10.254 ms from it, as TI-OS's Nucleus ticks. Without it the
 * timers fire at the average of where TI-OS's would. Call again to follow
 * TI-OS's own ticks; keep tick_us within half an hour of the times passed. */
void tipad_grid(TiPad *p, uint32_t tick_us);
/* One touchpad report: call for every report while the finger is down
 * (unchanged ones too: they keep the stroke alive, as the pad's own reports
 * do), and once with contact = false when it lifts.
 *
 * tipad_report is a CapTIvate pad (CX II from HW rev AK): TI-OS's driver
 * (0x100028fc) makes the step from the position, floor(delta / 2), and calls a
 * report "moved" only if an axis steps by more than 1; proximity is 30.
 *
 * tipad_report_raw takes what the driver delivers, for the Synaptics pad of
 * earlier CX IIs: TI-OS's driver there (tpd_sensor.c, 0x100035a4) takes the
 * step from the pad's own X/Y velocity registers (signed bytes), "moved" from
 * the pad's status (velocity non-zero) and the proximity it measures (0 to 255;
 * a firmer touch moves the pointer further, see send). prox < 0: the report
 * carries none (the last one stays in use, as in TI-OS). */
void tipad_report(TiPad *p, uint32_t ms, int x, int y, bool contact);
void tipad_report_raw(TiPad *p, uint32_t ms, int x, int y, bool contact, int rx, int ry, bool moved, int prox);
/* Run the OS timers up to ms (sends, end of stroke, hiding). */
void tipad_advance(TiPad *p, uint32_t ms);
/* the same with times in microseconds (the ms * 1000 timeline) */
void tipad_report_us(TiPad *p, uint32_t us, int x, int y, bool contact);
void tipad_report_raw_us(TiPad *p, uint32_t us, int x, int y, bool contact, int rx, int ry, bool moved, int prox);
void tipad_advance_us(TiPad *p, uint32_t us);
/* the first tick of the grid after us */
uint32_t tipad_next_tick(const TiPad *p, uint32_t us);
/* Pointer movement and taps since the last call. */
bool tipad_take(TiPad *p, int *dx, int *dy, int *taps);
static inline bool tipad_awake(const TiPad *p) { return p->awake; }
static inline bool tipad_touching(const TiPad *p) { return p->c4; }
void tipad_wake(TiPad *p, uint32_t ms);      /* show the pointer (e.g. it was handed over) */
void tipad_wake_until(TiPad *p, uint32_t due_us);   /* show it until due_us (it hides then) */
void tipad_sleep(TiPad *p);
