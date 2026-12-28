/* TI-OS's standby while nTune holds the USB port. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
/* On: standby only turns the display off, as with a charger plugged in, so the
 * music goes on. Off: as before; if the display is off by then, TI-OS goes on
 * into its deep standby. From the GUI task, TI-OS running. */
void ospower_hold(bool on);
const char *ospower_state(void);        /* for Diagnostics */
/* The battery is all but empty: TI-OS will switch the calculator off within half a minute, whatever runs. */
bool ospower_empty(void);
/* TI-OS's "Power Standby" setting in ms; 0 where it is not known. */
uint32_t ospower_standby_ms(void);
/* Standby now, as if TI-OS's own timer for it had just run out. */
void ospower_standby(void);
