/* cover.c SIZE OUT.raw PICTURE [STOPS]: what nTune makes of a picture file in a folder of its own. With STOPS that is
 * also given up at so many places, spread over the whole work: nothing may be left behind (the leak check at the end) */
#include "art.h"
#include <stdio.h>
#include <stdlib.h>
static long asked, stop_at = -1;
static bool stop(void) { return asked++ == stop_at; }
int main(int c, char **v)
{
    int n = atoi(v[1]); uint16_t *px = malloc((size_t)n * n * 2); uint32_t id;
    int ok = art_decode(v[3], n, px, &id, NULL, stop); long all = asked, stops = c > 4 ? atol(v[4]) : 0, bad = 0;
    printf("%d\n", ok);
    FILE *f = fopen(v[2], "wb"); fwrite(px, 2, (size_t)n * n, f); fclose(f);
    for (long i = 0; i < stops && i < all; ++i) {
        asked = 0; stop_at = stops < all ? i * all / stops : i;
        bad += art_decode(v[3], n, px, &id, NULL, stop) != -1;
    }
    if (bad) printf("%ld times it did not stop\n", bad);
    free(px);
    return ok != 1 || bad;
}
