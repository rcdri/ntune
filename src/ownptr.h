/* nTune's own pointer.
 *
 * With nTune resident every screen of it runs over a live TI-OS and uses
 * TI-OS's own pointer (osptr.h). This one is only for an OS version nTune
 * cannot stay resident in: there it runs like any Ndless program, with
 * TI-OS stopped, and moves a pointer itself, through a copy of TI-OS 6.4's
 * touchpad pipeline (tipad.c, padclock.c). */
#pragma once
#include <stdbool.h>
void ownptr_start(void);
/* Read the pad if it is time to and run the pipeline; call often. */
void ownptr_poll(bool force);
/* Movement and taps since the last call (pixels, y down). */
bool ownptr_take(int *dx, int *dy, int *taps);
bool ownptr_shown(void);
bool ownptr_touching(void);               /* a finger is on the pad */
void ownptr_wake(void);
/* The pad's button, now or since the last ownptr_presses_done(): anywhere, or in
 * one arrow area / the middle (an Ndless tpad_arrow). */
bool ownptr_pressed(void);
bool ownptr_pressed_at(int arrow);
void ownptr_presses_done(void);
void ownptr_idle(void);                  /* between frames, nothing playing */
void ownptr_describe(char *b, unsigned n);
