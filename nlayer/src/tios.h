/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
/* What nLayer uses of TI-OS: functions and data at the addresses of one exact build, checked before use. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <os.h>
#include <libndls.h>

typedef struct {
    /* the C library of TI-OS */
    void *(*malloc)(size_t);
    void (*free)(void *);
    void *(*realloc)(void *, size_t);
    void *(*fopen)(const char *, const char *);
    int (*fread)(void *, int, int, void *);
    int (*fwrite)(const void *, int, int, void *);
    int (*fclose)(void *);
    int (*fseek)(void *, long, int);
    long (*ftell)(void *);
    int (*remove)(const char *);
    int (*rename)(const char *, const char *);
    int (*stat)(const char *, struct nuc_stat *);
    int (*mkdir)(const char *, int);
    int (*rmdir)(const char *);
    void *(*opendir)(const char *);
    void *(*readdir)(void *);
    int (*closedir)(void *);
    /* Nucleus */
    void *(*current_task)(void);
    int (*create_task)(void *tcb, const char *name, void (*entry)(unsigned, void *), unsigned argc, void *argv, void *stack, unsigned size,
                       unsigned priority, unsigned slice, unsigned preempt, unsigned start);
    void (*rest)(unsigned ticks);
    /* events and the display */
    int (*get_event)(struct s_ns_event *);
    int (*send_event)(struct s_ns_event *);
    void (*refresh)(void *display);          /* have the picture copied to the display when its next frame begins */
    void (*hide_pointer)(void);
    /* dialogs, screens, the storage */
    int (*ask)(int, const uint16_t *title, const uint16_t *text, const uint16_t *first, int, const uint16_t *second, int, const char **);
    void (*home)(void);
    void (*browse)(int);
    int (*first)(void *, const char *);      /* Nucleus's NU_Get_First, NU_Done */
    int (*done)(void *);
} OsCalls;

typedef struct {
    uint32_t event_site, event_was[2];       /* in get_event, just after it has received one; it goes on after these two words */
    uint32_t event_skip;                     /* and here, if TI-OS need not know */
    uint32_t display;                        /* + 4 the picture */
    uint32_t queue;                          /* of events: + 0x1c its size, + 0x28 free, in words; 7 for each */
    uint32_t ticks, tick_num, tick_den;      /* ms = ticks * num / den */
    uint32_t heap;                           /* the address of the pool */
    uint32_t pointer, awake, shape, busy, touch, shown;
    uint32_t gui;                            /* points to the GUI's state: + 0x6e4 what is shown, there + 0x1c the view. The next word: open menus and dialogs */
} OsData;

extern const OsCalls *os;                    /* NULL: not a TI-OS that is known */
extern const OsData *osd;
bool os_find(void);

#define R32(a) (*(volatile uint32_t *)(uintptr_t)(a))
int os_view(void);                           /* 0 home, 1 document, 2 Scratchpad, 3 page sorter, 4 file browser; -1: unknown */
unsigned os_menus(void);                     /* how many menus, dialogs and lists are open on top of it */
bool os_heap_block(uintptr_t at, uintptr_t *from, uintptr_t *to);    /* the block of TI-OS's heap that holds AT */
void os_sync_code(const void *p, size_t n);  /* after writing code */
void os_flush(const void *p, size_t n);      /* write back and forget what the data cache has of it */
static inline void os_barrier(void) { __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" ::"r"(0) : "memory"); }
