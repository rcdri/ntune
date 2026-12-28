/* For a report (Settings > Diagnostics, key S): what the finger, TI-OS's pointer and the hot corner did
 * lately, and how fast this calculator is. tests/emu/replay.py plays the finger back in the emulator and
 * compares. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { TR_TOUCH = 1, TR_PRESS = 2, TR_SHOWN = 4, TR_REST = 8, TR_OFF = 16, TR_OURS = 32, TR_ASLEEP = 64, TR_LATE = 128 };

/* The pad and the pointer as they are now, every tick (10 ms) from nTune's task: kept if anything is new. */
void trace_step(uint32_t now_ms, bool known, int px, int py, unsigned flags);
/* All of it as text, oldest first: one "ms reports x y px py flags" a line, the first two since the line before.
 * Returns the length. */
size_t trace_text(char *b, size_t room);
#define TRACE_TEXT 147456u              /* always enough */
/* Runs a few loops of known length (about 0.1 s in all) and reads 3 x 64 KB of the file at PATH, if any. */
size_t measure_text(char *b, size_t room, const char *path);
