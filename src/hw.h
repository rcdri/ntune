/* Low-level helpers: 32 kHz clock, watchdog, CPU interrupts, cache maintenance. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define R32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define R8(a)  (*(volatile uint8_t *)(uintptr_t)(a))

void hw_init(void);
void hw_end(void);
uint32_t hw_ticks(void);              /* raw 32768 Hz timer, for short spans */
uint32_t hw_ms(void);                 /* monotonic milliseconds since hw_init */
uint32_t hw_us(void);                 /* the same clock in microseconds (wraps every 71 min) */
bool hw_clock_check(void);            /* false: it did not go as it should, and has been started again */
/* TI-OS's tick timer: when it next fires (hw_us time) and its period in
 * 32 kHz cycles; false if it is not running as a periodic interrupt timer */
bool hw_os_tick(uint32_t *next_us, uint32_t *period);
void hw_service(void);                /* call often: feeds the watchdog while interrupts are off */
void hw_wait_ms(uint32_t ms);
void hw_irq_off(void);                /* freeze TI-OS (IRQ + FIQ off) */
void hw_irq_on(void);
bool hw_irqs_are_off(void);
uint32_t hw_crit_enter(void);         /* IRQ + FIQ off for a few microseconds; returns the old state */
void hw_crit_exit(uint32_t saved);
void hw_dma_clean(const void *p, size_t size);
void hw_dma_invalidate(const void *p, size_t size);
void hw_sync_code(const void *p, unsigned n);       /* after changing code */
void hw_barrier(void);
uint32_t hw_seconds(void);            /* the calculator's clock, which goes on in its deep standby (hw_ms does not) */
bool hw_display_on(void);             /* TI-OS switches the display's controller off in standby */
