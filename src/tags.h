/* Metadata: ID3v2.2/2.3/2.4 + ID3v1 (MP3), Vorbis comments (FLAC), RIFF INFO (WAV),
 * and cover art (embedded APIC / PICTURE, or cover.jpg etc. next to the file).
 * All text is converted to Latin-1, the character set of the player's font. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char title[96], artist[72], album[72], albumartist[72];
    uint16_t track, disc, year;
    uint32_t dur_ms;
    uint32_t odd_artist, odd_album, odd_albumartist;    /* of the characters that the font does not have ('?'), 0: none */
} TagInfo;

bool tags_read(const char *path, TagInfo *t);
/* Returns malloc'd encoded image bytes (JPEG/PNG) or NULL. */
uint8_t *art_find(const char *path, size_t *len);

/* text helpers */
void utf8_to_latin1(char *dst, size_t cap, const uint8_t *src, size_t n);
char fold_char(unsigned char c);                 /* lower case, accents removed */
bool text_contains_folded(const char *hay, const char *needle_folded);
int text_cmp_folded(const char *a, const char *b);
