/* The hot corner: rest the pointer in the top-left corner and the transport
 * panel opens. Only the rule, no hardware: fed with TI-OS's pointer about 100
 * times a second, by nTune's own task over TI-OS and by its screens' loop.
 *
 * A finger that rests is never quite still, and TI-OS's pointer answers that
 * noise with a slow creep, always the same way: down and to the left, about 5
 * pixels a second (measured with OS 6.4.0.74's own touchpad code and 2 to 8
 * units of noise; its small steps are rounded towards that side). Lifting the
 * finger can push it a few pixels too. So arriving means the corner itself,
 * but a rest that has begun goes on until the pointer has clearly gone.
 *
 * The creep also leaves the arrow a few pixels off when the finger goes or
 * TI-OS hides it. The next stroke then starts from there, and the one that
 * wakes a hidden pointer does not even move it: until the arrow has left the
 * corner, a new touch next to it is as good as one in it.
 *
 * And TI-OS sometimes takes its arrow away for a tenth of a second, when its
 * clock goes and an app has set the pointer's shape meanwhile; the next report
 * of the finger brings it back. That does not end a rest, but it cannot be
 * completed before the arrow shows again. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define CORNER_X     1            /* the arrow's tip stops here, in every TI-OS app: distances are from this point */
#define CORNER_Y     2
#define CORNER_ENTER 4            /* px: a rest begins within this */
#define CORNER_HOLD  32           /* and goes on while the pointer stays within this */
#define CORNER_LEAVE 14           /* further away it has left the corner */
#define CORNER_BUSY  10           /* a press further away than this is for something else there: no panel then */
#define CORNER_BLINK 500          /* ms: hidden for no longer than this the pointer was not away */
#define CORNER_GONE  64           /* the user has gone on to something else (creeping takes 12 s to get here) */

typedef struct {
    volatile bool off;            /* has opened (or was called off): not again before it leaves, hides or is touched anew */
    volatile bool resting;
    volatile bool been;           /* has been in the corner and has not left it since */
    volatile bool shown, touched; /* as of the last step */
    volatile uint32_t since;      /* ms: when this rest began */
    unsigned rests, opens;        /* for Diagnostics */
    volatile uint32_t seen;       /* ms: when the pointer last showed */
} Corner;

/* The pointer now, at now_ms, and whether a finger is on the pad (false where
 * that is not known). True once per rest, when it has lasted dwell_ms. A
 * pointer that is asleep (not shown) is nowhere: waking it starts afresh. */
bool corner_step(Corner *c, uint32_t now_ms, bool shown, bool touched, int x, int y, uint32_t dwell_ms);
/* The time was up, but TI-OS is busy and cannot open anything yet. True once the pointer has been taken
 * clearly away: the panel must not come any more, it would open over something else, by itself. */
bool corner_lapsed(Corner *c, bool shown, int x, int y);
/* The pad was pressed with the pointer at (x, y). */
void corner_press(Corner *c, int x, int y);
/* The panel is open or has just closed: nothing until something new happens. FINGER: one is on the
 * pad already, so it is not a new touch; without one the next touch is, however soon it comes. */
void corner_block(Corner *c, bool finger);
/* How far the current rest has come, 0..256; 0 also for the first quarter
 * second, so that passing through the corner shows nothing. */
int corner_progress(const Corner *c, uint32_t now_ms, uint32_t dwell_ms);
