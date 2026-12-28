/* Opening ntune.tns while nTune is resident. Ndless would read, unpack and start all of it, half a second or more with the
 * storage busy, only for that copy to ask the resident one for its screens. The resident nTune stands in front of
 * Ndless's own hook in TI-OS and answers for the files it knows to be itself; everything else goes on to Ndless, and
 * nTune knows that another program comes. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct { char name[60]; uint32_t size, changed; } OwnFile;
#define OWN_FILES 4

/* PATH (as main() got it) is a copy of this very build: noted in L, in place of the oldest if it is full. */
void reopen_know(OwnFile l[OWN_FILES], const char *path);
/* This very build has just been loaded once more: from the file that was opened last. */
void reopen_learn(OwnFile l[OWN_FILES]);
/* From now on opening one of the files in L calls opened() instead, and other() comes before any other program. False: another OS or
 * Ndless, or Ndless's hook is not there yet; nothing was changed. To be called again and again: Ndless's installer may run twice,
 * and then its hook is in front again. */
bool reopen_install(const OwnFile l[OWN_FILES], void (*opened)(void), void (*other)(void));
