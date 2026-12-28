/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
/* Between nLayer's own files. */
#pragma once
#include "hub.h"
#include "tios.h"
extern Hub *hub;
extern HubApp own;                           /* this program */
extern uint16_t *layer_target;               /* what layer_draw.c draws on: a picture 320 wide */
void own_wake(void);                         /* TI-OS's GUI task has something to do */
bool own_awake_needed(void);
void screen_event(struct s_ns_event *e);     /* one of TI-OS's, while the program's screen is open */
void patches_lift(uint16_t *picture);        /* what is under all patches, in a copy of TI-OS's picture */
void patches_event(const struct s_ns_event *e);      /* TI-OS is about to do something with it */
bool patches_input(struct s_ns_event *e);    /* a click or key for one of this program's; true: TI-OS must not have it */
bool patches_keep(void);                     /* those that TI-OS has painted over again; false: there are none to look after */
void patches_drop(void);                     /* this program's go */
volatile uint16_t *os_picture(void);         /* TI-OS's picture, or NULL */
void ask_event(const struct s_ns_event *e);
bool event_for_sleep(const struct s_ns_event *e), event_for_link(const struct s_ns_event *e);
void direct_start(void);
extern volatile unsigned direct_refused;     /* how often TI-OS had no memory */
