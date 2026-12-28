#pragma once
#include <stdint.h>
#include <stdbool.h>
#define NTUNE_VERSION "1.4.1"

typedef struct {
    int accent;          /* index into the accent palette */
    bool art;            /* decode cover art */
    int corner_ms;       /* hot-corner dwell time */
    int theme;           /* 0 Tide (the default, DESIGN.md), 1 Midnight */
} UiConfig;
extern UiConfig ucfg;

void ui_init(void);
bool ui_frame(void);                 /* one round of nTune's screens: input, and drawing if due; false = leave */
void ui_toast(const char *msg);      /* from any task */
void ui_busy(const char *msg);       /* draw a blocking message right now */
void ui_scan_progress(int files, int at, int fresh, const char *current);
void ui_library_changed(void);
void ui_pause(void);                 /* give up the CPU until the next tick */

/* Not resident: nTune runs like any Ndless program, TI-OS stopped, with a
 * pointer of its own. Call once after ui_init. */
void ui_standalone(void);

/* resident (over TI-OS) */
extern bool ui_active;
void ui_paint_overlay(void);                        /* nLayer's task, 10 times a second */
bool ui_dark(void);                                 /* the display is off: nothing of nTune's may open */
void ui_corner_watch(void);                         /* nTune's task, every tick (or nLayer's) */
bool ui_corner_overdue(void);                       /* that task has not come round to it for a while */
void ui_corner_press(int x, int y);                 /* OS event thread: the pad was pressed there */
bool ui_corner_pending(void);                       /* the event thread should open the panel */
struct s_ns_event;
void ui_os_standby(const struct s_ns_event *e);      /* every event of TI-OS: is its display on? */
bool ui_os_asleep(void);                             /* it is not, or about to go off */
unsigned ui_os_naps(void);                           /* how many times it has gone off */
void ui_corner_describe(char *b, unsigned n);       /* hot-corner state, for Diagnostics */
bool ui_os_pointer_poll(void);                      /* OS event thread */
bool ui_run_over_os(bool again);                          /* OS event thread */
bool ui_for_link(const struct s_ns_event *e);        /* TI's link waits for TI-OS's answer to this event */
bool ui_made_way(void);                              /* that is why ui_run_over_os() has returned */

/* main.c */
void app_rescan(void);                              /* the user asked for it in Settings */
void app_refresh(void);                             /* nTune's screens open again: is there new music? */
void app_save(void);                                /* the queue and position, and changed settings */
