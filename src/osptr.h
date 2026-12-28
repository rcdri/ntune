/* TI-OS's own pointer. On the CX II it is the LCD controller's hardware
 * cursor (PL111 at 0xC0000000): the sprite lives in cursor RAM, the position
 * in the cursor XY register, and bit 0 of the cursor control register shows
 * or hides it. TI-OS's touch task moves it from the touchpad's interrupts,
 * above every other task that matters here, so it keeps moving, at TI-OS's own
 * speed, while nTune draws. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* The tip of its arrow in screen coordinates, and whether it shows. False: not
 * known (keep the last position). */
bool osptr_now(int *x, int *y, bool *shown);
/* A finger is on the pad: 1, 0, or -1 where the OS is not known. */
int osptr_touching(void);
unsigned osptr_ghosts(void);            /* how many fingers TI-OS believed in that were not there, for Diagnostics */
/* Move it by (dx, dy) pixels as TI-OS's touchpad driver would (it shows it
 * too); only while TI-OS runs, exact OS only. */
bool osptr_move_by(int dx, int dy);
/* Give it TI-OS's plain arrow while nTune's screens are up (call now and then:
 * it puts the arrow back if TI-OS loaded something else), and what it had
 * before when they close. */
void osptr_arrow(bool on);
/* On nTune's screens: no arrow left standing while TI-OS's pointer sleeps. */
void osptr_settle(void);
/* After reading TI-OS's events, while nTune has the screen: no clock (hourglass). */
void osptr_not_busy(void);
const char *osptr_mode(void);      /* how it is read, for Diagnostics */
/* one line for the USB log */
void osptr_describe(char *buf, unsigned len);
/* the pad's last report as it came: where, touched, pressed, and how many there were. False on another OS */
bool osptr_pad(uint16_t *x, uint16_t *y, bool *touch, bool *press, uint32_t *reports);

/* TI-OS's Handheld Setup touchpad settings, or -1 where the OS is not one
 * whose tables are known: Pointer Speed 0 (Slow), 2 (Normal) or 4 (Fast),
 * and "Enable tapping to click" (0/1). */
int osptr_speed_setting(void);
int osptr_tap_setting(void);
/* The touchpad TI-OS drives: 0 CapTIvate (CX II from HW rev AK), 1 Synaptics
 * (earlier CX IIs), -1 unknown OS. */
int osptr_pad_type(void);
