/* library.c scan|recall|full FOLDER LIST: the library as nTune has it, as text (library.py looks at it) */
#include "library.h"
#include <stdio.h>
#include <string.h>
int main(int c, char **v)
{
    uint64_t f = 5;
    bool ok = !strcmp(v[1], "recall") ? library_recall(v[2], v[3], &f) : library_scan(v[2], v[3], !strcmp(v[1], "full"), 5, NULL);
    printf("ok %d\n", ok);
    for (int i = 0; i < lib.nalbums; ++i) printf("album %s|%s|%d\n", lib.albums[i].name, lib.albums[i].artist, lib.albums[i].ntracks);
    for (int i = 0; i < lib.nartists; ++i) printf("artist %s|%d|%d\n", lib.artists[i].name, lib.artists[i].nalbums, lib.artists[i].ntracks);
    for (int i = 0; i < lib.nfolders; ++i) printf("folder %s|%d\n", lib.folders[i].name, lib.folders[i].ntracks);
    library_free();
    return 0;
}
