/* The one heap that TI-OS and all programs share. malloc and files themselves: nLayer leads them straight to TI-OS's functions (its src/direct.c),
 * for nTune, its codecs and newlib, so any task may use them. */
#pragma once
#include <stdbool.h>
/* bytes free in it; 0: not known on this OS */
unsigned heap_free(void);
/* How often TI-OS has had no memory for nTune. Something has failed since that was WAS: for want of memory? (TI-OS's files and folders
 * need some, too, and only fail.) */
unsigned heap_refusals(void);
bool heap_starved(unsigned was);
void heap_forgive(unsigned was);             /* that it did not get so much at once does not count */
