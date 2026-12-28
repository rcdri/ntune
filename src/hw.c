/* The cache maintenance for USB transfers comes from nMedia (https://github.com/GigaZelensky/Nspire-MediaPlayer-Ndless,
 * Copyright (C) 2026 GigaZelensky, GPL v3), modified. */
#include "hw.h"

/* First timer of the 0x900C0000 block, programmed exactly like otgprobe /
 * nMedia: 32768 Hz, 32-bit, free running, counting down. */
#define TMR_LOAD 0x900C0000u
#define TMR_VAL  0x900C0004u
#define TMR_CTL  0x900C0008u
#define TMR_SRC  0x900C0080u
#define WD_LOAD  0x90060000u
#define WD_LOCK  0x90060C00u

static uint32_t saved_ctl, saved_src, saved_load;
static uint32_t last_ticks, kick_ticks, ms_frac;
static uint32_t ms_now;
static uint64_t ticks_total;            /* 32 kHz cycles since hw_init (jumps left out) */
static uint32_t saved_cpsr;
static bool irq_off;

static inline uint32_t ticks(void) { return 0u - R32(TMR_VAL); }
static inline uint32_t cpsr_get(void)
{
    uint32_t c;
    __asm__ volatile("mrs %0, cpsr" : "=r"(c));
    return c;
}
static inline void cpsr_c_set(uint32_t c) { __asm__ volatile("msr cpsr_c, %0" ::"r"(c) : "memory", "cc"); }

static uint32_t ctl_reads, src_reads;
static void timer_start(void)
{
    R32(TMR_CTL) = 0;
    R32(TMR_SRC) = 0x0A;
    R32(TMR_LOAD) = 0xFFFFFFFFu;
    R32(TMR_CTL) = 0x82;
    for (volatile unsigned i = 0; i < 20000; ++i) {}
    last_ticks = kick_ticks = ticks();
    ctl_reads = R32(TMR_CTL);
    src_reads = R32(TMR_SRC);
}
void hw_init(void)
{
    saved_ctl = R32(TMR_CTL);
    saved_src = R32(TMR_SRC);
    saved_load = R32(TMR_LOAD);
    timer_start();
    ms_now = 0;
    ms_frac = 0;
    ticks_total = 0;
}

void hw_end(void)
{
    if (irq_off) hw_irq_on();
    R32(TMR_CTL) = 0;
    R32(TMR_SRC) = saved_src;
    R32(TMR_LOAD) = saved_load;
    R32(TMR_CTL) = saved_ctl;
}

uint32_t hw_ticks(void) { return ticks(); }

/* Another program, a game, may have taken this timer for itself and have left it stopped, or at another speed; and nobody knows what it
 * is like after every kind of sleep. With this clock standing still nTune's corner would never open again. So nTune's task looks here
 * every 10 ms: is it still set as it was, and does it go as fast as the calculator's own clock, which counts seconds? Starting it once
 * more does no harm. */
bool hw_clock_check(void)
{
    static uint32_t s0, ms0;
    static unsigned tries;                      /* a register that never reads the same says nothing: the speed does then */
    uint32_t s = hw_seconds(), ms = hw_ms(), ds = s - s0;
    bool same = R32(TMR_CTL) == ctl_reads && R32(TMR_SRC) == src_reads && R32(TMR_LOAD) == 0xFFFFFFFFu;
    if (same) tries = ds < 6 ? tries : 0;
    else same = ++tries > 10;
    if (same && ds < 6) return true;
    int32_t off = (int32_t)(ms - ms0 - ds * 1000u);
    s0 = s;
    ms0 = ms;
    if (same && (ds > 1000 || (off > -1500 && off < 1500))) return true;
    uint32_t c = hw_crit_enter();
    timer_start();
    hw_crit_exit(c);
    return false;
}

uint32_t hw_crit_enter(void)
{
    uint32_t c = cpsr_get();
    cpsr_c_set(c | 0xC0);
    return c;
}
void hw_crit_exit(uint32_t saved) { cpsr_c_set(saved); }

/* with interrupts off */
static void advance(void)
{
    uint32_t t = ticks(), d = t - last_ticks;
    last_ticks = t;
    /* TI-OS may reload the timer while interrupts are on; a jump of more
     * than 10 s is a discontinuity, not elapsed time. */
    if (d <= 327680u) {
        uint32_t v = d * 1000u + ms_frac;
        ms_now += v >> 15;
        ms_frac = v & 32767u;
        ticks_total += d;
    }
}

uint32_t hw_ms(void)
{
    /* called from the GUI side and from the OS display timer: keep it atomic */
    uint32_t c = cpsr_get();
    cpsr_c_set(c | 0xC0);
    advance();
    uint32_t r = ms_now;
    cpsr_c_set(c);
    return r;
}

uint32_t hw_us(void)
{
    uint32_t c = cpsr_get();
    cpsr_c_set(c | 0xC0);
    advance();
    uint32_t r = (uint32_t)((ticks_total * 15625u) >> 9);
    cpsr_c_set(c);
    return r;
}

/* TI-OS's tick timer: the second timer block (0x900D0000), counting the
 * 32 kHz clock (through a prescaler: TI-OS 6.4 counts 21 steps of 16 cycles)
 * down to zero, interrupting and reloading there. It keeps counting while
 * TI-OS is frozen or its handler is not running. */
#define OSTMR_LOAD 0x900D0000u
#define OSTMR_VAL  0x900D0004u
#define OSTMR_CTL  0x900D0008u

bool hw_os_tick(uint32_t *next_us, uint32_t *period)
{
    uint32_t ctl = R32(OSTMR_CTL), load = R32(OSTMR_LOAD);
    /* enabled, periodic, interrupting, not one-shot, a known prescaler */
    if ((ctl & 0xE1) != 0xE0 || (ctl & 0x0C) == 0x0C || load < 1 || load > 65535) return false;
    uint32_t div = 1u << (ctl & 0x0C), per = (load + 1) * div, mask = ctl & 2 ? 0xFFFFFFFFu : 0xFFFFu;
    if (per < 32 || per > 65536) return false;
    uint32_t c = cpsr_get();
    cpsr_c_set(c | 0xC0);
    advance();
    /* Its count only shows where the prescaler is when it steps: wait for a
     * step (at most one prescaler period), then the phase is known to a read. */
    uint32_t start = ticks(), a = start, v = R32(OSTMR_VAL) & mask;
    if (div > 1) {
        uint32_t v0 = v;
        do {
            a = ticks();
            v = R32(OSTMR_VAL) & mask;
        } while (v == v0 && a - start <= 2 * div + 4);
        if (v == v0) {
            cpsr_c_set(c);
            return false;
        }
    }
    uint64_t at = ticks_total + (a - last_ticks);
    cpsr_c_set(c);
    if (v > load) return false;
    /* it interrupts when it steps to zero: v more steps (zero: this step) */
    *next_us = (uint32_t)(((at + (uint64_t)v * div) * 15625u) >> 9);
    *period = per;
    return true;
}

static void wd_kick(void)
{
    uint32_t load = R32(WD_LOAD);
    if (!load) return;
    R32(WD_LOCK) = 0x1ACCE551u;
    R32(WD_LOAD) = load;
    R32(WD_LOCK) = 0;
}

void hw_service(void)
{
    if (!irq_off) return;
    uint32_t t = ticks();
    if (t - kick_ticks > 3277u) {       /* ~100 ms, as TI-OS would */
        wd_kick();
        kick_ticks = t;
    }
}

void hw_wait_ms(uint32_t ms)
{
    uint32_t s = ticks(), n = (uint32_t)(((uint64_t)ms << 15) / 1000u) + 1;
    while (ticks() - s < n) hw_service();
    hw_ms();
}

void hw_irq_off(void)
{
    if (irq_off) return;
    saved_cpsr = cpsr_get();
    cpsr_c_set(saved_cpsr | 0xC0);
    irq_off = true;
    kick_ticks = ticks();
    wd_kick();
}

void hw_irq_on(void)
{
    if (!irq_off) return;
    wd_kick();
    irq_off = false;
    cpsr_c_set(saved_cpsr);
}

bool hw_irqs_are_off(void) { return irq_off; }

void hw_barrier(void)
{
    unsigned zero = 0;
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" ::"r"(zero) : "memory");
}

void hw_dma_clean(const void *p, size_t size)
{
    uintptr_t end = ((uintptr_t)p + size + 31) & ~(uintptr_t)31;
    for (uintptr_t a = (uintptr_t)p & ~(uintptr_t)31; a < end; a += 32)
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" ::"r"(a) : "memory");
    hw_barrier();
}

void hw_dma_invalidate(const void *p, size_t size)
{
    uintptr_t end = ((uintptr_t)p + size + 31) & ~(uintptr_t)31;
    for (uintptr_t a = (uintptr_t)p & ~(uintptr_t)31; a < end; a += 32)
        __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" ::"r"(a) : "memory");
}
/* After changing code: only its own lines. (Ndless's clear_cache() throws both
 * whole caches away; what an interrupt wrote just before that would be lost.) */
void hw_sync_code(const void *p, unsigned n)
{
    uint32_t first = (uint32_t)(uintptr_t)p & ~31u, end = (uint32_t)(uintptr_t)p + n, zero = 0;
    for (uint32_t a = first; a < end; a += 32)
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" ::"r"(a) : "memory");      /* data cache: write it back */
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" ::"r"(zero) : "memory");
    for (uint32_t a = first; a < end; a += 32)
        __asm__ volatile("mcr p15, 0, %0, c7, c5, 1" ::"r"(a) : "memory");       /* instruction cache: fetch it anew */
}

uint32_t hw_seconds(void) { return R32(0x90090000u); }
bool hw_display_on(void) { return (R32(0xC0000018u) & 0x801u) == 0x801u; }      /* the controller, and its power to the panel */
