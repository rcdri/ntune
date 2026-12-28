#include "library.h"
#include "keep.h"
#include "tags.h"
#include "decoder.h"
#include "hw.h"
#include "mem.h"
#include "native.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

Library lib;

/* The library's memory, also what is needed only to make it (mem.h) */
static Mem all = {&all, &all};

/* ------------------------------------------------------------- pool */
typedef struct Block { struct Block *next; size_t used, cap; char data[]; } Block;
static Block *pool;

static const char *pool_dup(const char *s)
{
    size_t n = strlen(s) + 1;
    if (!pool || pool->used + n > pool->cap) {
        size_t cap = n > 65536 ? n : 65536;
        Block *b = mem_malloc(sizeof(Block) + cap);
        b->next = pool;
        b->used = 0;
        b->cap = cap;
        pool = b;
    }
    char *p = pool->data + pool->used;
    memcpy(p, s, n);
    pool->used += n;
    return p;
}

/* ------------------------------------------------------------- walk */
typedef struct { char *path; uint32_t size; } FileEnt;
static FileEnt *files;
static int nfiles, capfiles;
static bool too_little;         /* memory. (With a folder or a file open the scan cannot just end) */
static unsigned refused;
static void failed(void) { if (native_starved(refused)) too_little = true; }     /* something of TI-OS's: for want of memory? */

static void add_file(const char *path, uint32_t size)
{
    if (nfiles == capfiles) {
        int nc = capfiles ? capfiles * 2 : 256;
        FileEnt *n = mem_realloc(files, (size_t)nc * sizeof *files);
        if (!n) { too_little = true; return; }
        files = n;
        capfiles = nc;
    }
    char *s = mem_strdup(path);
    if (!s) { too_little = true; return; }
    files[nfiles].path = s;
    files[nfiles++].size = size;
}

/* stat() looks for a file in its folder from the beginning: for all files of a folder of 300 that takes TI-OS 5 s. But an open folder
 * begins with what its file system knows of the entry that readdir() returns next (Nucleus's DSTAT), so all of it can be read there. */
enum { DSTAT_NAME = 0x0d, DSTAT_ATTR = 0x10d, DSTAT_SIZE = 0x120, DSTAT_END = 0x124 };

static void walk(const char *dir, int depth, ScanProgress cb)
{
    if (depth > 10 || nfiles >= 20000) return;
    DIR *d = opendir(dir);
    if (!d) { failed(); return; }
    struct dirent *e;
    char path[400];
    uint8_t next[DSTAT_END];
    enum { UNKNOWN, YES, NO } quick = UNKNOWN;
    while (!too_little && (memcpy(next, d, sizeof next), e = readdir(d))) {
        hw_service();
        if (cb) cb(nfiles, 0, 0, NULL);
        if (e->d_name[0] == '.') continue;
        /* Only songs and folders are of interest; every other document's name ends in .tns */
        size_t n = strlen(e->d_name);
        if (n > 4 && !strcasecmp(e->d_name + n - 4, ".tns") && audio_format_of(e->d_name) == FMT_UNKNOWN) continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        bool folder = next[DSTAT_ATTR] & 0x10, same = !strncmp((const char *)next + DSTAT_NAME, e->d_name, DSTAT_ATTR - DSTAT_NAME);
        uint32_t size = next[DSTAT_SIZE] | (uint32_t)next[DSTAT_SIZE + 1] << 8 | (uint32_t)next[DSTAT_SIZE + 2] << 16 | (uint32_t)next[DSTAT_SIZE + 3] << 24;
        if (quick != YES || !same) {
            /* the first one is asked for in both ways: TI-OS may be another one */
            struct stat st;
            if (stat(path, &st)) { failed(); continue; }
            bool real = S_ISDIR(st.st_mode);
            if (quick == UNKNOWN) quick = same && folder == real && (real || size == (uint32_t)st.st_size) ? YES : NO;
            folder = real;
            size = (uint32_t)st.st_size;
        }
        if (folder) walk(path, depth + 1, cb);
        else if (audio_format_of(e->d_name) != FMT_UNKNOWN && size > 64) add_file(path, size);
    }
    closedir(d);
}

/* ------------------------------------------------------------- cache */
typedef struct { const char *path; uint32_t size; TagInfo t; } CacheEnt;
static CacheEnt *cache;
static int ncache;
static bool cache_old;                  /* it lacks something: the tags of some songs have to be read again */
static uint64_t cache_free_space;       /* what was free when the list was written, 0: it does not say */

static int cache_cmp(const void *a, const void *b) { return strcmp(((const CacheEnt *)a)->path, ((const CacheEnt *)b)->path); }

static char *field(char **p)
{
    char *s = *p, *t = strchr(s, '\t');
    if (t) { *t = 0; *p = t + 1; }
    else { char *nl = strchr(s, '\n'); if (nl) *nl = 0; *p = s + strlen(s); }
    return s;
}

static void cache_load(const char *path)
{
    cache_free_space = 0;
    cache_old = false;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char line[1024];
    int cap = 0;
    if (!fgets(line, sizeof line, f) || strncmp(line, "ntune-cache 1", 13)) { fclose(f); return; }
    for (const char *p = line + 13 + (line[13] == ' '); *p >= '0' && *p <= '9'; ++p) cache_free_space = cache_free_space * 10 + (uint64_t)(*p - '0');
    while (!too_little && fgets(line, sizeof line, f)) {
        char *p = line;
        CacheEnt c;
        memset(&c, 0, sizeof c);
        c.size = (uint32_t)strtoul(field(&p), NULL, 10);
        c.t.dur_ms = (uint32_t)strtoul(field(&p), NULL, 10);
        c.t.track = (uint16_t)atoi(field(&p));
        c.t.disc = (uint16_t)atoi(field(&p));
        c.t.year = (uint16_t)atoi(field(&p));
        const char *fp = field(&p);
        snprintf(c.t.title, sizeof c.t.title, "%s", field(&p));
        snprintf(c.t.artist, sizeof c.t.artist, "%s", field(&p));
        snprintf(c.t.album, sizeof c.t.album, "%s", field(&p));
        snprintf(c.t.albumartist, sizeof c.t.albumartist, "%s", field(&p));
        /* Lists before nTune 1.3.12 do not say what got lost there: then that song's tags are read again */
        if (!*p && (strchr(c.t.artist, '?') || strchr(c.t.album, '?') || strchr(c.t.albumartist, '?'))) { cache_old = true; continue; }
        c.t.odd_artist = (uint32_t)strtoul(field(&p), NULL, 16);
        c.t.odd_album = (uint32_t)strtoul(field(&p), NULL, 16);
        c.t.odd_albumartist = (uint32_t)strtoul(field(&p), NULL, 16);
        if (!fp[0]) continue;
        if (ncache == cap) {
            cap = cap ? cap * 2 : 256;
            CacheEnt *n = mem_realloc(cache, (size_t)cap * sizeof *n);
            if (!n) { too_little = true; break; }
            cache = n;
        }
        c.path = mem_strdup(fp);
        if (!c.path) { too_little = true; break; }
        cache[ncache++] = c;
    }
    fclose(f);
    qsort(cache, (size_t)ncache, sizeof *cache, cache_cmp);
}

static const CacheEnt *cache_get(const char *path)
{
    int lo = 0, hi = ncache - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2, c = strcmp(cache[m].path, path);
        if (!c) return &cache[m];
        if (c < 0) lo = m + 1; else hi = m - 1;
    }
    return NULL;
}

static void clean(char *s) { for (; *s; ++s) if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' '; }

static void cache_save(const char *path, uint64_t free_space)
{
    char dir[256];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) { *slash = 0; mkdir(dir, 0755); }
    char fresh[128];
    keep_name(path, fresh);
    FILE *f = fopen(fresh, "wb");
    if (!f) return;
    fprintf(f, "ntune-cache 1 %lu\n", (unsigned long)(free_space > 0xFFFFFFFFu ? 0xFFFFFFFFu : free_space));
    for (int i = 0; i < lib.ntracks; ++i) {
        const Track *t = &lib.tracks[i];
        char ti[96], ar[72], al[72], aa[72];
        snprintf(ti, sizeof ti, "%s", t->title); clean(ti);
        snprintf(ar, sizeof ar, "%s", t->artist); clean(ar);
        snprintf(al, sizeof al, "%s", t->album); clean(al);
        snprintf(aa, sizeof aa, "%s", t->albumartist); clean(aa);
        fprintf(f, "%lu\t%lu\t%u\t%u\t%u\t%s\t%s\t%s\t%s\t%s\t%lx\t%lx\t%lx\n", (unsigned long)t->size, (unsigned long)t->dur_ms, t->track,
                t->disc, t->year, t->path, ti, ar, al, aa, (unsigned long)t->odd_artist, (unsigned long)t->odd_album,
                (unsigned long)t->odd_albumartist);
    }
    bool ok = !ferror(f);
    keep_done(path, !fclose(f) && ok);
}

static void cache_free(void)
{
    for (int i = 0; i < ncache; ++i) mem_free((void *)cache[i].path);
    mem_free(cache);
    cache = NULL;
    ncache = 0;
}

/* ------------------------------------------------------------- grouping */
static const char *skip_the(const char *s)
{
    if ((s[0] == 'T' || s[0] == 't') && (s[1] == 'h' || s[1] == 'H') && (s[2] == 'e' || s[2] == 'E') && s[3] == ' ')
        return s + 4;
    return s;
}

static int cmp_title(const void *a, const void *b)
{
    const Track *x = &lib.tracks[*(const int *)a], *y = &lib.tracks[*(const int *)b];
    int c = text_cmp_folded(x->title, y->title);
    return c ? c : text_cmp_folded(x->artist, y->artist);
}
static int cmp_album_track(const void *a, const void *b)
{
    const Track *x = &lib.tracks[*(const int *)a], *y = &lib.tracks[*(const int *)b];
    if (x->disc != y->disc) return x->disc - y->disc;
    if (x->track != y->track) return x->track - y->track;
    return strcmp(x->path, y->path);
}
static int cmp_path(const void *a, const void *b)
{
    return strcmp(lib.tracks[*(const int *)a].path, lib.tracks[*(const int *)b].path);
}
/* by folder, so that all songs of one are together: "Music/C.mp3" comes after "Music/B/1.mp3" */
static int cmp_folder(const void *a, const void *b)
{
    const char *x = lib.tracks[*(const int *)a].path, *y = lib.tracks[*(const int *)b].path;
    size_t n = (size_t)(strrchr(x, '/') - x), m = (size_t)(strrchr(y, '/') - y);
    int c = memcmp(x, y, n < m ? n : m);
    return c ? c : n != m ? (n < m ? -1 : 1) : cmp_path(a, b);
}

typedef struct { const char *key; int track; uint32_t odd; } KeyRef;     /* odd: two different names may both be "????" */
static bool same_key(const KeyRef *x, const KeyRef *y) { return x->odd == y->odd && !text_cmp_folded(x->key, y->key); }
static int cmp_key(const void *a, const void *b)
{
    const KeyRef *x = a, *y = b;
    int c = text_cmp_folded(x->key, y->key);
    return c ? c : x->odd != y->odd ? (x->odd < y->odd ? -1 : 1) : x->track - y->track;
}

static char *dirname_of(const char *path)
{
    char *d = mem_strdup(path);
    char *s = strrchr(d, '/');
    if (s) *s = 0;
    return d;
}

static void build_groups(const char *root)
{
    int n = lib.ntracks;
    lib.by_title = mem_malloc(sizeof(int) * (size_t)(n ? n : 1));
    for (int i = 0; i < n; ++i) lib.by_title[i] = i;
    qsort(lib.by_title, (size_t)n, sizeof(int), cmp_title);

    /* albums: key = album name + (album artist, or the folder when there is none) */
    KeyRef *keys = mem_malloc(sizeof(KeyRef) * (size_t)(n ? n : 1));
    char **keystr = mem_malloc(sizeof(char *) * (size_t)(n ? n : 1));
    for (int i = 0; i < n; ++i) {
        const Track *t = &lib.tracks[i];
        char *dir = dirname_of(t->path);
        size_t len = strlen(t->album) + strlen(t->albumartist) + strlen(dir) + 4;
        keystr[i] = mem_malloc(len);
        snprintf(keystr[i], len, "%s\x01%s", t->album, t->albumartist[0] ? t->albumartist : dir);
        mem_free(dir);
        keys[i].key = keystr[i];
        keys[i].track = i;
        keys[i].odd = t->odd_album * 31u + (t->albumartist[0] ? t->odd_albumartist : 0);
    }
    qsort(keys, (size_t)n, sizeof *keys, cmp_key);
    lib.albums = mem_calloc((size_t)(n ? n : 1), sizeof(Album));
    lib.nalbums = 0;
    for (int i = 0; i < n;) {
        int j = i;
        while (j < n && same_key(&keys[j], &keys[i])) ++j;
        Album *a = &lib.albums[lib.nalbums];
        ++lib.nalbums;
        a->tracks = mem_malloc(sizeof(int) * (size_t)(j - i));
        a->ntracks = j - i;
        bool same_artist = true;
        for (int k = i; k < j; ++k) {
            int t = keys[k].track;
            a->tracks[k - i] = t;
            lib.tracks[t].album_id = lib.nalbums - 1;
            a->dur_ms += lib.tracks[t].dur_ms;
            if (lib.tracks[t].year > a->year) a->year = lib.tracks[t].year;
            if (text_cmp_folded(lib.tracks[t].artist, lib.tracks[keys[i].track].artist)
                || lib.tracks[t].odd_artist != lib.tracks[keys[i].track].odd_artist) same_artist = false;
        }
        qsort(a->tracks, (size_t)a->ntracks, sizeof(int), cmp_album_track);
        const Track *t0 = &lib.tracks[a->tracks[0]];
        a->name = t0->album;
        a->artist = t0->albumartist[0] ? t0->albumartist : same_artist ? t0->artist : "Various Artists";
        a->odd_artist = t0->albumartist[0] ? t0->odd_albumartist : same_artist ? t0->odd_artist : 0;
        i = j;
    }
    for (int i = 0; i < n; ++i) mem_free(keystr[i]);
    mem_free(keystr);

    /* artists: grouped by album artist */
    KeyRef *ak = mem_malloc(sizeof(KeyRef) * (size_t)(lib.nalbums ? lib.nalbums : 1));
    for (int i = 0; i < lib.nalbums; ++i) { ak[i].key = skip_the(lib.albums[i].artist); ak[i].track = i; ak[i].odd = lib.albums[i].odd_artist; }
    qsort(ak, (size_t)lib.nalbums, sizeof *ak, cmp_key);
    lib.artists = mem_calloc((size_t)(lib.nalbums ? lib.nalbums : 1), sizeof(Artist));
    lib.nartists = 0;
    for (int i = 0; i < lib.nalbums;) {
        int j = i;
        while (j < lib.nalbums && same_key(&ak[j], &ak[i])) ++j;
        Artist *r = &lib.artists[lib.nartists];
        r->name = lib.albums[ak[i].track].artist;
        r->albums = mem_malloc(sizeof(int) * (size_t)(j - i));
        r->nalbums = j - i;
        for (int k = i; k < j; ++k) {
            r->albums[k - i] = ak[k].track;
            r->ntracks += lib.albums[ak[k].track].ntracks;
            lib.albums[ak[k].track].artist_id = lib.nartists;
        }
        /* oldest album first, then by name */
        for (int x = 1; x < r->nalbums; ++x)
            for (int y = x; y > 0; --y) {
                Album *p = &lib.albums[r->albums[y - 1]], *q = &lib.albums[r->albums[y]];
                bool swap = p->year != q->year ? (p->year > q->year && q->year) || !p->year : text_cmp_folded(p->name, q->name) > 0;
                if (!swap) break;
                int tmp = r->albums[y - 1]; r->albums[y - 1] = r->albums[y]; r->albums[y] = tmp;
            }
        ++lib.nartists;
        i = j;
    }
    for (int i = 0; i < n; ++i) lib.tracks[i].artist_id = lib.albums[lib.tracks[i].album_id].artist_id;
    mem_free(ak);

    /* folders */
    int *byp = mem_malloc(sizeof(int) * (size_t)(n ? n : 1));
    for (int i = 0; i < n; ++i) byp[i] = i;
    qsort(byp, (size_t)n, sizeof(int), cmp_folder);
    lib.folders = mem_calloc((size_t)(n ? n : 1), sizeof(Folder));
    lib.nfolders = 0;
    size_t rl = strlen(root);
    for (int i = 0; i < n;) {
        char *d = dirname_of(lib.tracks[byp[i]].path);
        int j = i;
        while (j < n) {
            char *e = dirname_of(lib.tracks[byp[j]].path);
            bool same = !strcmp(e, d);
            mem_free(e);
            if (!same) break;
            ++j;
        }
        Folder *fo = &lib.folders[lib.nfolders];
        fo->path = pool_dup(d);
        const char *shown = fo->path;
        if (!strncmp(shown, root, rl)) shown += rl;
        if (*shown == '/') ++shown;
        char nm[200];
        utf8_to_latin1(nm, sizeof nm, (const uint8_t *)(*shown ? shown : "My Documents"), strlen(*shown ? shown : "My Documents"));
        fo->name = pool_dup(nm);
        fo->tracks = mem_malloc(sizeof(int) * (size_t)(j - i));
        fo->ntracks = j - i;
        for (int k = i; k < j; ++k) { fo->tracks[k - i] = byp[k]; lib.tracks[byp[k]].folder_id = lib.nfolders; }
        qsort(fo->tracks, (size_t)fo->ntracks, sizeof(int), cmp_album_track);
        ++lib.nfolders;
        mem_free(d);
        i = j;
    }
    mem_free(byp);
    mem_free(keys);
}

void library_free(void)
{
    mem_drop(&all);
    memset(&lib, 0, sizeof lib);
    pool = NULL;
    files = NULL;
    cache = NULL;
    nfiles = capfiles = ncache = 0;
}

static int cmp_track_path(const void *a, const void *b) { return strcmp(((const Track *)a)->path, ((const Track *)b)->path); }

static void files_free(void)
{
    for (int i = 0; i < nfiles; ++i) mem_free(files[i].path);
    mem_free(files);
    files = NULL;
    nfiles = capfiles = 0;
}

typedef struct { const char *root, *cache_path; bool full, recall; uint64_t *free_space; ScanProgress cb; bool there; } Scan;

static void look(void *x)
{
    Scan *s = x;
    refused = native_refusals();
    if (!s->full) cache_load(s->cache_path);
    if (!s->recall) walk(s->root, 0, s->cb);
    else {
        *s->free_space = cache_free_space;
        if (!cache_free_space || cache_old) return;
        for (int i = 0; i < ncache; ++i) add_file(cache[i].path, cache[i].size);
    }
    s->there = !too_little;
}

static void make(void *x)
{
    Scan *s = x;
    lib.tracks = mem_calloc((size_t)(nfiles ? nfiles : 1), sizeof(Track));
    int fresh = 0;
    for (int i = 0; i < nfiles; ++i) {
        const CacheEnt *c = cache_get(files[i].path);
        TagInfo ti;
        if (c && c->size == files[i].size) ti = c->t;
        else {
            if (s->cb) s->cb(nfiles, i, fresh, files[i].path);
            if (!tags_read(files[i].path, &ti)) {
                failed();
                if (too_little) return;         /* no reason to forget that song */
                continue;
            }
            ++fresh;
        }
        Track *t = &lib.tracks[lib.ntracks];
        t->path = pool_dup(files[i].path);
        t->title = pool_dup(ti.title);
        t->artist = pool_dup(ti.artist[0] ? ti.artist : (ti.albumartist[0] ? ti.albumartist : "Unknown Artist"));
        if (ti.album[0]) t->album = pool_dup(ti.album);
        else {
            /* no album tag: use the folder name */
            char dir[300];
            snprintf(dir, sizeof dir, "%s", files[i].path);
            char *e = strrchr(dir, '/');
            if (e) *e = 0;
            e = strrchr(dir, '/');
            const char *base = e ? e + 1 : dir;
            char nm[96];
            utf8_to_latin1(nm, sizeof nm, (const uint8_t *)base, strlen(base));
            t->album = pool_dup(!strcmp(dir, s->root) ? "Unknown Album" : nm);
        }
        t->albumartist = pool_dup(ti.albumartist);
        t->dur_ms = ti.dur_ms;
        t->size = files[i].size;
        t->track = ti.track;
        t->disc = ti.disc ? ti.disc : 1;
        t->year = ti.year;
        t->odd_artist = ti.artist[0] ? ti.odd_artist : ti.odd_albumartist;
        t->odd_album = ti.odd_album;
        t->odd_albumartist = ti.odd_albumartist;
        ++lib.ntracks;
    }
    files_free();
    qsort(lib.tracks, (size_t)lib.ntracks, sizeof(Track), cmp_track_path);
    uint64_t now = *s->free_space, off = now > cache_free_space ? now - cache_free_space : cache_free_space - now;
    if (fresh || ncache != lib.ntracks || s->full || off > 100000u) cache_save(s->cache_path, now);
    cache_free();
    build_groups(s->root);
}

/* The library as it was stays until there is a new one */
static bool scan(Scan *s)
{
    Library was = lib;
    Mem kept;
    mem_move(&kept, &all);
    library_free();
    too_little = false;
    if (mem_try(&all, false, look, s) && s->there && mem_try(&all, true, make, s) && !too_little) {
        mem_drop(&kept);
        return true;
    }
    library_free();
    lib = was;
    mem_move(&all, &kept);
    return false;
}

bool library_scan(const char *root, const char *cache_path, bool full, uint64_t free_space, ScanProgress cb)
{
    return scan(&(Scan){root, cache_path, full, false, &free_space, cb, false});
}
bool library_recall(const char *root, const char *cache_path, uint64_t *free_space)
{
    return scan(&(Scan){root, cache_path, false, true, free_space, NULL, false});
}

int library_find_path(const char *path)
{
    int lo = 0, hi = lib.ntracks - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2, c = strcmp(lib.tracks[m].path, path);
        if (!c) return m;
        if (c < 0) lo = m + 1; else hi = m - 1;
    }
    return -1;
}

int library_find_moved(const char *path, uint32_t size)
{
    const char *name = strrchr(path, '/'), *n;
    for (int i = 0; name && i < lib.ntracks; ++i)
        if (lib.tracks[i].size == size && (n = strrchr(lib.tracks[i].path, '/')) && !strcmp(n, name)) return i;
    return -1;
}
