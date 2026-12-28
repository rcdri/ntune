/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
/* The hub's code. It runs from a copy in TI-OS's heap: only calls among these functions, no variables but the Hub's, no C library, not even
 * the memcpy that the compiler makes by itself (tools/check_hub.py looks at the result). */
#include "hub.h"

/* get_event has just received (r0 is 1) an event (r4). In place of the "mov r5, r0; mov r0, r4" there it jumps to the gate. */
__asm__(".section .text.layer_hub, \"ax\", %progbits\n"
        ".arm\n.balign 32\n"
        ".global layer_hub_begin\nlayer_hub_begin:\n"
        ".global layer_hub_vars\nlayer_hub_vars:\n"
        "layer_hub_ptr:  .word 0\n"          /* the Hub */
        "layer_hub_on:   .word 0\n"          /* where get_event goes on */
        "layer_hub_skip: .word 0\n"          /* and where, if TI-OS need not know of the event */
        ".global layer_hub_gate\nlayer_hub_gate:\n"
        "    mov r5, r0\n"
        "    cmp r0, #1\n"
        "    bne 1f\n"
        "    stmfd sp!, {r0-r3, r12, lr}\n"
        "    ldr r0, layer_hub_ptr\n"
        "    mov r1, r4\n"
        "    bl layer_hub_event\n"
        "    cmp r0, #0\n"
        "    ldmfd sp!, {r0-r3, r12, lr}\n"
        "    mov r0, r4\n"
        "    ldrne pc, layer_hub_skip\n"
        "1:  mov r0, r4\n"
        "    ldr pc, layer_hub_on\n"
        ".global layer_hub_task\nlayer_hub_task:\n"      /* Nucleus does not care how a stack is aligned, the compiler does */
        "    bic sp, sp, #7\n"
        "    mov r0, r1\n"
        "    bl layer_hub_worker\n"
        "    b layer_hub_task\n"
        ".text\n");

#define HUB __attribute__((section(".text.layer_hub"), used, noinline))

HUB void layer_hub_sweep(Hub *h)
{
    if (h->depth) return;                               /* somebody may still be in there */
    for (HubApp *volatile *at = &h->first; *at;) {
        HubApp *a = *at;
        bool busy = !a->gone;
        for (HubWorker *w = h->workers; w && !busy; w = w->next) busy = w->owner == a;
        if (busy) { at = (HubApp *volatile *)&a->next; continue; }
        void *block = a->block;
        *at = a->next;
        if (block) h->free(block);
    }
}

HUB int layer_hub_event(Hub *h, struct s_ns_event *e)
{
    if (h->current_task() != h->gui) return 0;
    ++h->depth;
    for (HubApp *a = h->first, *next; a; a = next) {
        next = a->next;
        if (!a->gone) a->event(a, e);
    }
    --h->depth;
    layer_hub_sweep(h);
    return !(e->type & 0xFFu);
}

HUB void layer_hub_worker(HubWorker *w)
{
    for (;;) {
        if (w->run) {
            w->run(w->arg);
            w->run = 0;
            w->owner = 0;
        }
        w->hub->rest(3);
    }
}

__asm__(".section .text.layer_hub, \"ax\", %progbits\n"
        ".balign 4\n.global layer_hub_end\nlayer_hub_end:\n"
        ".text\n");
