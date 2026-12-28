/* usbparse.c ROUNDS SEED: what nTune's parser makes of damaged and invented USB configurations, pieced together from two real kinds of earphones */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "hw.h"
static uint32_t registers[128];
#undef R32
#undef R8
#define R8(a) (((uint8_t *)registers)[(a) & 511u])
#define R32(a) registers[((a) & 511u) / 4]
#include "usb_audio.c"
static uint32_t rs = 1;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
/* EarPods-like: UAC2, 44.1/48 kHz, 16 and 24 bit; and a UAC1 headset */
static const uint8_t uac2[] = {9,2,0,0,2,1,0,0x80,50, 9,4,0,0,0,1,1,0x20,0, 9,0x24,1,0,2,4,46,0,0, 8,0x24,0x0a,9,3,7,0,0, 17,0x24,2,1,1,1,0,9,2,3,0,0,0,0,0,0,0, 12,0x24,3,2,2,4,0,1,9,0,0,0,
    9,4,1,0,0,1,2,0x20,0, 9,4,1,1,1,1,2,0x20,0, 16,0x24,1,1,0,1,1,0,0,0,2,3,0,0,0,0, 6,0x24,2,1,2,16, 7,5,1,13,192,0,1, 8,0x25,1,0,0,0,0,0,
    9,4,1,2,1,1,2,0x20,0, 16,0x24,1,1,0,1,1,0,0,0,2,3,0,0,0,0, 6,0x24,2,1,3,24, 7,5,1,13,0x20,1,1, 8,0x25,1,0,0,0,0,0};
static const uint8_t uac1[] = {9,2,0,0,3,1,0,0x80,50, 9,4,0,0,0,1,1,0,0, 10,0x24,1,0,1,40,0,2,1,2, 12,0x24,2,1,1,1,0,2,3,0,0,0, 9,0x24,3,3,1,3,0,1,0, 9,4,1,0,0,1,2,0,0, 9,4,1,1,1,1,2,0,0, 7,0x24,1,1,1,1,0,
    14,0x24,2,1,2,2,16,2,0x44,0xac,0,0x80,0xbb,0, 9,5,1,9,192,0,1,0,0, 7,0x25,1,1,0,0,0, 9,4,2,0,1,3,0,0,0, 9,0x21,0x11,1,0,1,0x22,20,0, 7,5,0x83,3,4,0,10};
#include "ab13x.inc"
int main(int c, char **v)
{
    test_ab13x();
    long n = atol(v[1]), good = 0; rs = (uint32_t)atol(v[2]) * 2654435761u + 1;
    for (long r = 0; r < n; ++r) {
        uint8_t *d = malloc(2048); unsigned m = 0;
        const uint8_t *src = rnd() & 1 ? uac2 : uac1; unsigned len = src == uac2 ? sizeof uac2 : sizeof uac1;
        /* pieces of both, repeated, left out, changed */
        while (m < 2048 && rnd() % 12) {
            unsigned from = 0, i = 0, k = rnd() % 24;
            while (k-- && i + src[i] < len) i += src[i];
            from = i; unsigned l = src[from]; if (m + l > 2048) l = 2048 - m;
            for (unsigned rep = 1 + (rnd() % 6 == 0) * (rnd() % 20); rep-- && m + l <= 2048; m += l) memcpy(d + m, src + from, l);
            if (rnd() % 5 == 0 && m) d[m - 1 - rnd() % (m < 16 ? m : 16)] = rnd() % 3 ? (uint8_t)rnd() : (rnd() & 1 ? 255 : 0);
            if (rnd() % 9 == 0) src = src == uac2 ? uac1 : uac2, len = src == uac2 ? sizeof uac2 : sizeof uac1;
        }
        if (rnd() % 10 == 0) for (m = rnd() % 2049, len = 0; len < m; ++len) d[len] = (uint8_t)rnd();
        uint8_t *e = malloc(m ? m : 1); memcpy(e, d, m); free(d);        /* exactly as long as it is */
        Stream best; memset(&best, 0, sizeof best); loglen = 0;
        parse_config(e, (int)m, &best);
        if (best.valid) { ++good; if (best.nrates > 8 || best.channels > 8 || best.subslot > 4 || best.maxpkt > 0x7ff) { printf("odd result: %u rates\n", best.nrates); return 1; } }
        free(e);
    }
    printf("%ld rounds, %ld usable\n", n, good);
}
uint32_t hw_ms(void) { return ticks; } void hw_service(void) { service_usb(); } void hw_barrier(void) {} void hw_wait_ms(uint32_t m) { ticks += m; } bool hw_irqs_are_off(void) { return true; } uint32_t hw_ticks(void) { return 0; }
uint32_t hw_crit_enter(void) { return 0; } void hw_crit_exit(uint32_t s) {} void hw_dma_clean(const void *p, size_t s) {} void hw_dma_invalidate(const void *p, size_t s) {} void hw_irq_off(void) {} void hw_irq_on(void) {}
bool ostask_available(void) { return false; } void ostask_sleep(unsigned t) {} bool hw_os_tick(uint32_t *a, uint32_t *b) { return false; }
