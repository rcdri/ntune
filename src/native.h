/* The C library's calls into TI-OS, made directly.
 *
 * An Ndless program calls TI-OS through a software interrupt, and Ndless's
 * handler for it keeps the return address in two global slots: enough for one
 * thread of control. Once nTune is resident there are two, TI-OS's GUI task
 * and nTune's own audio task. If the audio task has to wait for the storage in
 * the middle of such a call, and the GUI task comes back from one first, it
 * returns to the audio task's address and the calculator crashes.
 *
 * After native_start() nTune, its codecs and newlib reach malloc, the files and
 * folders through ordinary calls to the OS functions themselves (from Ndless's
 * own table, as resident.c captured it), which any task can make. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
/* once the resident framework is in place; false: an OS function is not where
 * it should be, and nothing changes */
bool native_start(void);
bool native_active(void);
/* Bytes free in the one heap TI-OS and its programs share; 0: not known on this OS. */
unsigned native_heap_free(void);
/* How often TI-OS has had no memory for nTune. Something has failed since that was WAS: for want of memory? (TI-OS's files and folders
 * need some, too, and only fail.) */
unsigned native_refusals(void);
bool native_starved(unsigned was);
void native_forgive(unsigned was);           /* that it did not get so much at once does not count */
/* The block of that heap which holds AT: a resident program's, say. False: none, or not known on this OS. */
bool native_heap_block(uintptr_t at, uintptr_t *from, uintptr_t *to);
