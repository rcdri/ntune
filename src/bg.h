#pragma once
/* nTune beside TI-OS, as a program of nLayer's */
#include <stdbool.h>
int bg_main(const char *file, void (*set_up)(void));      /* does not come back if it stays. FILE: main()'s argv[0], opening that again is quick then */
void bg_open_ui(void);       /* nTune's screens open, as soon as TI-OS's GUI task comes to it */
void bg_wake(void);          /* that task has something to do for nTune. From any task */
extern bool g_os_live;       /* resident: TI-OS runs all the time */
