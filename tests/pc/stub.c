/* what the parsers need from the calculator, on the PC */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>
void hw_service(void) {}
uint32_t hw_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
uint32_t hw_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000000 + t.tv_nsec / 1000); }
bool g_os_live;
unsigned heap_free(void) { return 25u << 20; }
uint32_t hw_crit_enter(void) { return 0; }
void hw_crit_exit(uint32_t saved) {}
unsigned refusals;                      /* oom.c counts them */
unsigned heap_refusals(void) { return refusals; }
bool heap_starved(unsigned was) { return refusals != was; }
void heap_forgive(unsigned was) { refusals = was; }
