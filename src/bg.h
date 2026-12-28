#pragma once
#include <stdbool.h>
typedef enum {
    BG_UNAVAILABLE,          /* nTune cannot stay resident on this OS */
    BG_OLD_BUILD,            /* another build of nTune is resident */
    BG_INSTALLED,            /* this copy stays resident: call bg_ready() once it is set up */
    BG_ALREADY_RUNNING       /* this same build already is */
} BgStart;
BgStart bg_start(const char **error);
void bg_ready(void);
void bg_this_file(const char *path);     /* PATH, main()'s argv[0], is a copy of this build: opening it again is quick then */
void bg_open_ui(void);       /* the resident copy opens nTune's screens, as soon as this program has returned */
extern bool g_os_live;       /* resident: TI-OS runs all the time */
