/* A Nucleus PLUS task of nTune's own (TI-OS 6.4.0.74 on the CX II-T only). */
#pragma once
#include <stdbool.h>
bool ostask_available(void);                 /* the OS build matches */
bool ostask_start(void (*entry)(void), const char **why);
void ostask_start_feeder(void (*entry)(void));      /* a small one (4 KB of stack) above nearly all of TI-OS's: it must be brief */
void ostask_sleep(unsigned ticks);           /* only from task context (not interrupts) */
/* nTune's task below TI-OS's GUI task, or back above it. From anywhere, also
 * from a timer; nothing happens where TI-OS's routine is not known. */
void ostask_give_way(bool yes);
