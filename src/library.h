#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    const char *path, *title, *artist, *album, *albumartist;
    uint32_t dur_ms, size;
    uint16_t track, disc, year;
    int album_id, artist_id, folder_id;
    uint32_t odd_artist, odd_album, odd_albumartist;    /* see TagInfo */
} Track;

typedef struct {
    const char *name, *artist;
    int *tracks;            /* sorted by disc/track */
    int ntracks;
    uint32_t dur_ms;
    uint16_t year;
    int artist_id;
    uint32_t odd_artist;
} Album;

typedef struct {
    const char *name;
    int *albums;            /* sorted by year/name */
    int nalbums, ntracks;
} Artist;

typedef struct {
    const char *path;       /* full directory path */
    const char *name;       /* shown name (path below /documents) */
    int *tracks;
    int ntracks;
} Folder;

typedef struct {
    Track *tracks;
    int ntracks;
    int *by_title;          /* track ids sorted by title */
    Album *albums;
    int nalbums;            /* sorted by name */
    Artist *artists;
    int nartists;           /* sorted by name */
    Folder *folders;
    int nfolders;           /* sorted by path */
} Library;

extern Library lib;

typedef void (*ScanProgress)(int files, int at, int new_tags, const char *current);   /* at: index being read */
/* Look through all folders under ROOT; tags that the list in CACHE_PATH has are not read again unless FULL. FREE_SPACE is what
 * the storage has free now: the list keeps it. False: not enough memory, the library is as it was before. */
bool library_scan(const char *root, const char *cache_path, bool full, uint64_t free_space, ScanProgress cb);
/* The library as that list has it, without a look at the folders. *FREE_SPACE: what was free then. False: no such list. */
bool library_recall(const char *root, const char *cache_path, uint64_t *free_space);
int library_find_path(const char *path);
/* one of that size with the file name that PATH has, in any folder */
int library_find_moved(const char *path, uint32_t size);
void library_free(void);
