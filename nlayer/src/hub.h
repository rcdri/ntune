/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
/* The hub: the one thing that all nLayer programs share. The first of them puts it into a block of TI-OS's heap, with its own copy of
 * the code in hub.c, so it belongs to no program and stays when that one is unloaded. It is found again through the place in get_event
 * that jumps to it. Whoever changes a struct here changes HUB_VERSION. */
#pragma once
#include "layer.h"
#include <os.h>
#include <libndls.h>

#define HUB_MAGIC 0x5259414cu            /* "LAYR" */
#define HUB_VERSION 4u
#define HUB_WAKE  0x4c57u                /* an event of type 0 with this for a key says only that there is something to do */

typedef struct HubApp {                  /* one for each program, in its own memory */
    struct HubApp *next;
    uint32_t id;
    const char *version;
    uint32_t sum;                        /* of its code: with the version, what tells one build from another */
    void (*event)(struct HubApp *, struct s_ns_event *);
    void (*opened)(struct HubApp *);     /* its file has been opened again */
    bool (*leave)(struct HubApp *);      /* from the GUI task: come to an end; false: it cannot now */
    void (*show)(struct HubApp *);       /* open its screen, as the user would */
    const char *name;
    volatile uint32_t screen;            /* its screen is open */
    volatile uint32_t gone;              /* nothing calls it any more: its block can go when its workers are back */
    void *block;
} HubApp;

typedef struct HubWorker {               /* a task. TI-OS's tasks are never deleted: they wait here for the next program */
    struct HubWorker *next;
    struct Hub *hub;
    HubApp *volatile owner;
    void (*volatile run)(void *);
    void *volatile arg;
    uint32_t stack_size, priority;
    uint32_t tcb[64];
} HubWorker;

typedef struct Hub {
    uint32_t magic, version;
    HubApp *volatile first;
    HubWorker *volatile workers;
    LayerPatch *volatile patches;
    LayerPatch *volatile focus;          /* the one that gets the keys, of all programs */
    volatile uint32_t depth;             /* how many events are being looked at, one inside the other */
    volatile uint32_t screens;           /* open ones, of all programs */
    bool (*volatile over)(struct s_ns_event *);     /* sees the events first while a screen is open (layer_over_screens) */
    volatile uint32_t leave;             /* the screen that is open has to close */
    void *gui;                           /* TI-OS's GUI task */
    void *(*current_task)(void);
    void (*free)(void *);
    void (*rest)(unsigned);
    void (*sweep)(struct Hub *);         /* hub.c's functions, in the copy */
    void (*worker)(unsigned, void *);
} Hub;

/* hub.c, as it is linked into the program: copied from _begin to _end, right behind the Hub */
extern uint32_t layer_hub_begin[], layer_hub_end[], layer_hub_gate[], layer_hub_vars[], layer_hub_task[];
void layer_hub_sweep(Hub *h);
