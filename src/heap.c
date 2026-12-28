#include "heap.h"
#include "layer.h"
#include <stddef.h>

static volatile unsigned forgiven;
static unsigned refused(void) { unsigned n; layer_heap(&n); return n; }
unsigned heap_free(void) { return layer_heap(NULL); }
unsigned heap_refusals(void) { return refused() - forgiven; }
void heap_forgive(unsigned was) { forgiven = refused() - was; }
bool heap_starved(unsigned was) { unsigned f = heap_free(); return heap_refusals() != was || (f && f < 100000u); }
