/* what the parsers need from the calculator, on the PC */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>
void hw_service(void) {}
uint32_t hw_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
uint32_t hw_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000000 + t.tv_nsec / 1000); }
bool resident_ready(void) { return false; }
int resident_open(const char *p, int f, int m) { return -1; }
int resident_read(int fd, void *d, unsigned n) { return -1; }
int resident_close(int fd) { return -1; }
int resident_seek(int fd, int o, int w) { return -1; }
unsigned native_heap_free(void) { return 25u << 20; }
uint32_t hw_crit_enter(void) { return 0; }
void hw_crit_exit(uint32_t saved) {}
unsigned refusals;                      /* oom.c counts them */
unsigned native_refusals(void) { return refusals; }
bool native_starved(unsigned was) { return refusals != was; }
void native_forgive(unsigned was) { refusals = was; }
int resident_remove(const char *p) { return -1; }
int resident_rename(const char *a, const char *b) { return -1; }
