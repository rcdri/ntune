#pragma once
#include <stdint.h>
#include <stdbool.h>
/* The cover of a track, size x size RGB565: 1, or 0 if it has none. *id tells pictures apart; known() may supply
 * one already decoded for that id. stop() is asked every few ms of the up to some seconds this takes; when it
 * says true everything is given back and the result is -1. */
int art_decode(const char *track_path, int size, uint16_t *out, uint32_t *id, bool (*known)(uint32_t id, uint16_t *out), bool (*stop)(void));
/* art_find (tags.c) asks here too */
bool art_stopped(void);
