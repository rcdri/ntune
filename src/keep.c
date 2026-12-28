#include "keep.h"
#include "resident.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* TI-OS never renames a file over another one */
static bool drop(const char *p) { return !(resident_ready() ? resident_remove(p) : remove(p)); }
static bool name(const char *a, const char *b) { return !(resident_ready() ? resident_rename(a, b) : rename(a, b)); }
static bool there(const char *p) { struct stat st; return !stat(p, &st); }

void keep_name(const char *path, char out[128])
{
    size_t n = strlen(path);
    if (n > 4 && !strcmp(path + n - 4, ".tns")) n -= 4;
    snprintf(out, 128, "%.*s.new.tns", (int)n, path);
}
bool keep_done(const char *path, bool complete)
{
    char fresh[128];
    keep_name(path, fresh);
    if (!complete) { drop(fresh); return false; }
    if (there(path) && !drop(path)) return false;
    return name(fresh, path);
}
void keep_recover(const char *path)
{
    char fresh[128];
    keep_name(path, fresh);
    if (!there(fresh)) return;
    if (there(path)) drop(fresh);               /* perhaps only a part of it */
    else name(fresh, path);                     /* the old one goes only when this one is complete */
}

static bool put(const char *path, const char *text, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fwrite(text, 1, n, f) == n;
    return !fclose(f) && ok;
}
bool keep_write(const char *path, const char *text, size_t n)
{
    char fresh[128];
    keep_name(path, fresh);
    if (keep_done(path, put(fresh, text, n))) return true;
    /* The storage is too full for both. Then in its place, and the old text again if there is no room for the new one either. */
    char *old = NULL;
    size_t m = 0;
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long k = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (k > 0 && (old = malloc((size_t)k))) m = fread(old, 1, (size_t)k, f);
        fclose(f);
    }
    bool ok = put(path, text, n);
    if (ok) { if (there(fresh)) drop(fresh); }
    else if (old) put(path, old, m);
    free(old);
    return ok;
}
