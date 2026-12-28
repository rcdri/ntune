/* The same places in different builds of TI-OS. nTune's source names them as they are in OS 6.4.0.74 for the CX II-T; the CX II's has the same
 * functions and variables elsewhere. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
/* where that is in this calculator; 0: not known here. (On any other TI-OS nothing is translated: what is there does not look as expected.) */
uint32_t os_at(uint32_t cx2t);
/* are these N words there? In the CX II's build branches may go elsewhere, and addresses are translated */
bool os_same(uint32_t cx2t, const uint32_t *words, unsigned n);
#define OS_SAME(at, words) os_same(at, words, sizeof (words) / sizeof *(words))
