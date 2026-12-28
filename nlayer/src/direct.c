/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
/* The C library's calls into TI-OS, made directly.
 *
 * An Ndless program calls TI-OS through a software interrupt, and Ndless's handler keeps the return address in two global slots: enough
 * for one thread of control. With a task of the program's own there are two, and when both are in there at once the calculator crashes.
 * So malloc, files and folders go straight to TI-OS's functions, which any task may call. Linked with --wrap (layer_program() in
 * cmake/nLayer.cmake), so that this holds for newlib and other libraries in the program, too. */
#include <sys/stat.h>
#include "own.h"
#include <errno.h>
#include <fcntl.h>
#include <reent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile bool direct;
volatile unsigned direct_refused;
void direct_start(void) { os_barrier(); direct = true; }

/* ------------------------------------------------------------------------------------ memory: aligned to 8 bytes, which TI-OS's is not
 * always. The byte before a block is its distance from TI-OS's, as in Ndless's own library: what one has given the other can free. */
void *__real_malloc(size_t);
void __real_free(void *);
void *__real_realloc(void *, size_t);
static void *aligned(uint8_t *p)
{
    uint8_t *a = (uint8_t *)(((uintptr_t)p + 8) & ~(uintptr_t)7);
    a[-1] = (uint8_t)(a - p);
    return a;
}
void *__wrap_malloc(size_t n)
{
    void *m;
    if (!direct) m = __real_malloc(n);
    else {
        if (!n || n > 0x04000000u) return NULL;
        m = os->malloc(n + 8);
        if (m) m = aligned(m);
    }
    if (!m) ++direct_refused;
    return m;
}
void __wrap_free(void *m)
{
    if (!direct) __real_free(m);
    else if (m) os->free((uint8_t *)m - ((uint8_t *)m)[-1]);
}
void *__wrap_realloc(void *m, size_t n)
{
    if (!direct) return __real_realloc(m, n);
    if (!m) return __wrap_malloc(n);
    if (!n) { __wrap_free(m); return NULL; }
    if (n > 0x04000000u) return NULL;
    unsigned was = ((uint8_t *)m)[-1];
    uint8_t *p = os->realloc((uint8_t *)m - was, n + 8);
    if (!p) { ++direct_refused; return NULL; }
    uint8_t *a = (uint8_t *)(((uintptr_t)p + 8) & ~(uintptr_t)7);
    if ((unsigned)(a - p) != was) memmove(a, p + was, n);
    a[-1] = (uint8_t)(a - p);
    return a;
}
void *__wrap_calloc(size_t k, size_t n)
{
    uint64_t t = (uint64_t)k * n;
    if (!t || t > 0x04000000u) return NULL;
    void *p = __wrap_malloc((size_t)t);
    return p ? memset(p, 0, (size_t)t) : NULL;
}
void *__wrap__malloc_r(struct _reent *r, size_t n) { (void)r; return __wrap_malloc(n); }
void __wrap__free_r(struct _reent *r, void *m) { (void)r; __wrap_free(m); }
void *__wrap__realloc_r(struct _reent *r, void *m, size_t n) { (void)r; return __wrap_realloc(m, n); }
void *__wrap__calloc_r(struct _reent *r, size_t k, size_t n) { (void)r; return __wrap_calloc(k, n); }

/* ------------------------------------------------------------------------------------ files */
#define FD0 64                               /* lower numbers are libsyscalls' */
#define NFD 8
static void *file[NFD];
int __real__open(const char *, int, int);
int __real__close(int);
int __real__read(int, char *, int);
int __real__write(int, char *, int);
int __real__lseek(int, int, int);
int __real__stat(const char *, struct stat *);
int __real_mkdir(const char *, mode_t);
int __real_rename(const char *, const char *);
int __real_remove(const char *);
int __real_rmdir(const char *);
void *__real_nuc_opendir(const char *);
void *__real_nuc_readdir(void *);
int __real_nuc_closedir(void *);

/* newlib hands out its FILEs without a lock: two tasks that open files in the same moment could get the same one */
FILE *__real___sfp(struct _reent *);
FILE *__wrap___sfp(struct _reent *r)
{
    static volatile uint32_t busy;
    if (!direct) return __real___sfp(r);
    for (;;) {
        uint32_t was = layer_lock(), taken = busy;
        busy = 1;
        layer_unlock(was);
        if (!taken) break;
        os->rest(1);
    }
    FILE *f = __real___sfp(r);
    os_barrier();
    busy = 0;
    return f;
}

static int fail(int e) { errno = e; return -1; }
static void *file_of(int fd) { return fd >= FD0 && fd < FD0 + NFD ? file[fd - FD0] : NULL; }
int __wrap__open(const char *path, int flags, int perm)
{
    if (!direct) return __real__open(path, flags, perm);
    static char taken;
    /* fopen's modes say less than open's flags: is it there already, may it be made, does it lose what is in it? (Only to read it: fopen itself will
     * tell. TI-OS goes through the whole folder to answer that.) */
    struct nuc_stat st;
    int how = flags & O_ACCMODE;
    bool there = (how == O_RDONLY && !(flags & ~O_ACCMODE)) || os->stat(path, &st) >= 0;
    if (there && (flags & O_CREAT) && (flags & O_EXCL)) return fail(EEXIST);
    if (!there && !(flags & O_CREAT)) return fail(ENOENT);
    bool empty = !there || ((flags & O_TRUNC) && how != O_RDONLY);
    const char *mode = flags & O_APPEND ? (how == O_RDWR ? "a+b" : "ab") : empty ? "w+b" : how == O_RDONLY ? "rb" : "r+b";
    int k = 0;
    uint32_t was = layer_lock();
    while (k < NFD && file[k]) ++k;
    if (k < NFD) file[k] = &taken;
    layer_unlock(was);
    if (k == NFD) return fail(EMFILE);
    if ((flags & O_APPEND) && there && (flags & O_TRUNC)) { void *t = os->fopen(path, "wb"); if (t) os->fclose(t); }
    void *f = os->fopen(path, mode);
    file[k] = f;
    return f ? FD0 + k : fail(how == O_RDONLY ? ENOENT : EACCES);
}
int __wrap__close(int fd)
{
    if (fd < FD0) return __real__close(fd);
    void *f = file_of(fd);
    if (!f) return fail(EBADF);
    int r = os->fclose(f);
    file[fd - FD0] = NULL;
    return r ? fail(EIO) : 0;
}
int __wrap__read(int fd, char *p, int n)
{
    if (fd < FD0) return __real__read(fd, p, n);
    void *f = file_of(fd);
    if (!f) return fail(EBADF);
    int r = n > 0 ? os->fread(p, 1, n, f) : 0;
    return r < 0 ? fail(EIO) : r;
}
int __wrap__write(int fd, char *p, int n)
{
    if (fd < FD0) return __real__write(fd, p, n);
    void *f = file_of(fd);
    if (!f) return fail(EBADF);
    int r = n > 0 ? os->fwrite(p, 1, n, f) : 0;
    return r <= 0 && n > 0 ? fail(ENOSPC) : r;
}
int __wrap__lseek(int fd, int at, int whence)
{
    if (fd < FD0) return __real__lseek(fd, at, whence);
    void *f = file_of(fd);
    if (!f) return fail(EBADF);
    return os->fseek(f, at, whence) ? fail(EINVAL) : (int)os->ftell(f);
}
int __wrap__stat(const char *path, struct stat *st)
{
    if (!direct) return __real__stat(path, st);
    struct nuc_stat s;
    if (os->stat(path, &s) < 0) return fail(ENOENT);
    memset(st, 0, sizeof *st);
    st->st_dev = s.st_dev;
    st->st_ino = s.st_ino;
    st->st_mode = s.st_mode;
    st->st_nlink = s.st_nlink;
    st->st_size = s.st_size;
    st->st_mtim.tv_sec = (time_t)s.st_mtime;
    return 0;
}
int __wrap_mkdir(const char *path, mode_t mode) { return !direct ? __real_mkdir(path, mode) : os->mkdir(path, (int)mode) ? fail(EEXIST) : 0; }
int __wrap_rename(const char *a, const char *b) { return !direct ? __real_rename(a, b) : os->rename(a, b) ? fail(EACCES) : 0; }
int __wrap_remove(const char *path) { return !direct ? __real_remove(path) : os->remove(path) ? fail(ENOENT) : 0; }
int __wrap_rmdir(const char *path) { return !direct ? __real_rmdir(path) : os->rmdir(path) ? fail(EACCES) : 0; }
void *__wrap_nuc_opendir(const char *path) { return direct ? os->opendir(path) : __real_nuc_opendir(path); }
void *__wrap_nuc_readdir(void *d) { return direct ? os->readdir(d) : __real_nuc_readdir(d); }
int __wrap_nuc_closedir(void *d) { return direct ? os->closedir(d) : __real_nuc_closedir(d); }
