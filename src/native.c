/* The C library's calls into TI-OS, made directly. See native.h.
 *
 * Linked with --wrap (CMakeLists.txt): every use of malloc, fopen's _open and
 * so on, in nTune, the codecs and newlib itself, comes here. */
#include "native.h"
#include "hw.h"
#include "osmap.h"
#include "resident.h"
#include "ostask.h"
#include <os.h>
#include <syscall-list.h>
#include <errno.h>
#include <fcntl.h>
#include <reent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static struct {
    void *(*malloc)(size_t);
    void (*free)(void *);
    void *(*realloc)(void *, size_t);
    void *(*fopen)(const char *, const char *);
    int (*fread)(void *, int, int, void *);
    int (*fwrite)(const void *, int, int, void *);
    int (*fclose)(void *);
    int (*fseek)(void *, long, int);
    long (*ftell)(void *);
    int (*mkdir)(const char *, int);
    int (*stat)(const char *, struct nuc_stat *);
    void *(*opendir)(const char *);
    void *(*readdir)(void *);
    int (*closedir)(void *);
} os;
static volatile bool direct;

bool native_start(void)
{
    static const uint16_t nr[14] = {e_malloc, e_free, e_realloc, e_fopen, e_fread, e_fwrite, e_fclose,
                                    e_fseek, e_ftell, e_mkdir, e_stat, e_opendir, e_readdir, e_closedir};
    void *fn[14];
    for (int i = 0; i < 14; ++i)
        if (!(fn[i] = resident_native(nr[i]))) return false;
    memcpy(&os, fn, sizeof os);
    hw_barrier();
    direct = true;
    return true;
}
bool native_active(void) { return direct; }

/* ------------------------------------------------------------- memory */
/* TI-OS's blocks are not always 8-byte aligned. Same layout as libsyscalls (the
 * byte before the block is its distance from TI-OS's), so a block allocated by
 * one can be freed by the other. */
void *__real_malloc(size_t);
void __real_free(void *);
void *__real_realloc(void *, size_t);
void *__real_calloc(size_t, size_t);

static void *aligned(uint8_t *p)
{
    uint8_t *a = (uint8_t *)(((uintptr_t)p + 8) & ~(uintptr_t)7);
    a[-1] = (uint8_t)(a - p);
    return a;
}

static volatile unsigned refusals;
unsigned native_refusals(void) { return refusals; }
void native_forgive(unsigned was) { refusals = was; }
bool native_starved(unsigned was) { unsigned f = native_heap_free(); return refusals != was || (f && f < 100000u); }

void *__wrap_malloc(size_t n)
{
    void *p;
    if (!direct) p = __real_malloc(n);
    else {
        if (!n || n > 0x04000000u) return NULL;
        p = os.malloc(n + 8);
        if (p) p = aligned(p);
    }
    if (!p) ++refusals;
    return p;
}
void __wrap_free(void *m)
{
    if (!direct) { __real_free(m); return; }
    if (m) os.free((uint8_t *)m - ((uint8_t *)m)[-1]);
}
void *__wrap_realloc(void *m, size_t n)
{
    if (!direct) return __real_realloc(m, n);
    if (!m) return __wrap_malloc(n);
    if (!n) { __wrap_free(m); return NULL; }
    if (n > 0x04000000u) return NULL;
    unsigned was = ((uint8_t *)m)[-1];
    uint8_t *p = os.realloc((uint8_t *)m - was, n + 8);
    if (!p) { ++refusals; return NULL; }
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

/* -------------------------------------------------------------- files */
#define FD0 64                       /* ours; lower numbers are libsyscalls' */
#define NFD 8
static void *file[NFD];

int __real__open(const char *, int, int);
int __real__close(int);
int __real__read(int, char *, int);
int __real__write(int, char *, int);
int __real__lseek(int, int, int);
int __real__stat(const char *, struct stat *);
int __real_mkdir(const char *, mode_t);
void *__real_nuc_opendir(const char *);
void *__real_nuc_readdir(void *);
int __real_nuc_closedir(void *);

/* newlib gives out its FILEs without a lock: two tasks that open files in the same
 * moment could get the same one. (Closing one ends with a single store.) */
FILE *__real___sfp(struct _reent *);
FILE *__wrap___sfp(struct _reent *r)
{
    static volatile uint32_t busy;
    bool alone = !direct || hw_irqs_are_off() || !ostask_available();
    for (uint32_t was = 1; !alone; ostask_sleep(1)) {
        __asm__ volatile("swp %0, %0, [%1]" : "+r"(was) : "r"(&busy) : "memory");
        if (!was) break;
        was = 1;
    }
    FILE *f = __real___sfp(r);
    if (!alone) { hw_barrier(); busy = 0; }
    return f;
}

static int fail(int e) { errno = e; return -1; }
static void *file_of(int fd) { return fd >= FD0 && fd < FD0 + NFD ? file[fd - FD0] : NULL; }

int __wrap__open(const char *path, int flags, int perm)
{
    if (!direct) return __real__open(path, flags, perm);
    static char taken;
    int k = 0;
    uint32_t c = hw_crit_enter();
    while (k < NFD && file[k]) ++k;
    if (k < NFD) file[k] = &taken;   /* TI-OS opens the file with interrupts on */
    hw_crit_exit(c);
    if (k == NFD) return fail(EMFILE);
    int how = flags & O_ACCMODE;
    const char *mode = flags & O_APPEND ? (how == O_RDWR ? "a+b" : "ab") : how == O_WRONLY ? "wb" : how == O_RDWR ? (flags & O_TRUNC ? "w+b" : "r+b") : "rb";
    void *f = os.fopen(path, mode);
    file[k] = f;
    return f ? FD0 + k : fail(ENOENT);
}
int __wrap__close(int fd)
{
    if (fd < FD0) return __real__close(fd);
    void *f = file_of(fd);
    if (!f) return fail(EBADF);
    int r = os.fclose(f);
    file[fd - FD0] = NULL;
    return r ? fail(EIO) : 0;
}
int __wrap__read(int fd, char *p, int n)
{
    if (fd < FD0) return __real__read(fd, p, n);
    void *f = file_of(fd);
    if (!f) return fail(EBADF);
    int r = n > 0 ? os.fread(p, 1, n, f) : 0;
    return r < 0 ? fail(EIO) : r;
}
int __wrap__write(int fd, char *p, int n)
{
    if (fd < FD0) return __real__write(fd, p, n);
    void *f = file_of(fd);
    if (!f) return fail(EBADF);
    int r = n > 0 ? os.fwrite(p, 1, n, f) : 0;
    return r <= 0 && n > 0 ? fail(ENOSPC) : r;
}
int __wrap__lseek(int fd, int at, int whence)
{
    if (fd < FD0) return __real__lseek(fd, at, whence);
    void *f = file_of(fd);
    if (!f) return fail(EBADF);
    return os.fseek(f, at, whence) ? fail(EINVAL) : (int)os.ftell(f);
}
int __wrap__stat(const char *path, struct stat *st)
{
    if (!direct) return __real__stat(path, st);
    struct nuc_stat s;
    if (os.stat(path, &s) < 0) return fail(ENOENT);
    memset(st, 0, sizeof *st);
    st->st_dev = s.st_dev;
    st->st_ino = s.st_ino;
    st->st_mode = s.st_mode;
    st->st_nlink = s.st_nlink;
    st->st_size = s.st_size;
    st->st_mtim.tv_sec = (time_t)s.st_mtime;
    return 0;
}
int __wrap_mkdir(const char *path, mode_t mode)
{
    if (!direct) return __real_mkdir(path, mode);
    return os.mkdir(path, (int)mode) ? fail(EEXIST) : 0;
}
void *__wrap_nuc_opendir(const char *path) { return direct ? os.opendir(path) : __real_nuc_opendir(path); }
void *__wrap_nuc_readdir(void *d) { return direct ? os.readdir(d) : __real_nuc_readdir(d); }
int __wrap_nuc_closedir(void *d) { return direct ? os.closedir(d) : __real_nuc_closedir(d); }

/* OS 6.4.0.74: malloc (0x10420840) allocates from the Nucleus pool whose address
 * is at 0x113260e8; the pool counts its free bytes at +0x2c ("DYNA" at +0x14). */
static const volatile uint32_t *heap_pool(void)
{
    static const uint32_t sig[4] = {0xe59f304cu, 0xe1a02005u, 0xe5930000u, 0xe28d1004u};
    static int ok = -1;
    if (ok < 0) ok = OS_SAME(0x1042086cu, sig) && *(const volatile uint32_t *)os_at(0x104208c0u) == os_at(0x113260e8u);
    if (!ok) return NULL;
    uint32_t p = *(const volatile uint32_t *)os_at(0x113260e8u);
    if (p < 0x11000000u || p >= 0x14000000u || (p & 3u) || ((const volatile uint32_t *)p)[5] != 0x44594e41u) return NULL;
    return (const volatile uint32_t *)p;
}
unsigned native_heap_free(void)
{
    const volatile uint32_t *pool = heap_pool();
    return pool ? pool[11] | 1u : 0;
}
/* its blocks form a ring in the order of their addresses, each beginning with the next one and the previous one */
bool native_heap_block(uintptr_t at, uintptr_t *from, uintptr_t *to)
{
    const volatile uint32_t *pool = heap_pool();
    bool found = false;
    if (!pool) return false;
    uint32_t irq = hw_crit_enter(), first = pool[13], b = first;
    for (unsigned n = 0; n < 20000 && !found; ++n) {
        if (b < 0x11000000u || b >= 0x14000000u || (b & 3u)) break;
        uint32_t next = *(const volatile uint32_t *)(uintptr_t)b;
        if (b <= at && at < next) { *from = b; *to = next; found = true; }
        if (next == first) break;
        b = next;
    }
    hw_crit_exit(irq);
    return found;
}
