/* nTune's own files. The one that is there stays until the new one is complete: the calculator can be switched off in the middle. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
bool keep_write(const char *path, const char *text, size_t n);
/* the same in parts: write to this name, then keep_done() */
void keep_name(const char *path, char out[128]);
bool keep_done(const char *path, bool complete);
/* before it is read: the end of what was going on when the calculator was switched off */
void keep_recover(const char *path);
