#!/usr/bin/env python3
"""nTune's looks at TI-OS (OS_SAME in src/*.c), with src/osmap.c itself, on the memory of a calculator that somebody has sent a report of
(ntune-usb-report): osmap.py report.txt. Needs gcc -m32."""
import os, re, subprocess, sys, tempfile
here = os.path.dirname(os.path.abspath(__file__)); src = os.path.join(here, '..', '..', 'src'); W = {}
rep = open(sys.argv[1]).read(); W[0x10000020] = int(re.search(r'kind (\w+)', rep)[1], 16)
for l in rep.split('\n'):
    m = re.match(r'\s*(?:\d+\t)?\s*([0-9a-f]{8}) \S+ (x1|\d+/\d+) ([0-9a-f]{8}) : (.*)', l)
    if m and m[1] < '10c4e000':
        for i, x in enumerate(m[4].split()): W[int(m[3], 16) + 4 * i] = int(x, 16)
tests = []
for f in ('bg', 'native', 'ospower', 'osptr', 'ostask', 'reopen'):
    s = re.sub(r'/\*.*?\*/', ' ', open(f'{src}/{f}.c').read(), flags=re.S); s = re.sub(r'\bOS_CURSOR_SET\b(?!\s+0x)', '0x1000983cu', s)
    for at, name in re.findall(r'OS_SAME\((0x\w+), (\w+)\)', s):
        d = [m for m in re.finditer(r'uint32_t [^;{}]*\b' + name + r'\[\d*\] = \{([^}]*)\}', s) if m.start() < s.index(f'OS_SAME({at}, {name})')][-1]; tests.append((f, at, name, d[1]))
    for at, w in re.findall(r'\{(0x\w+), \{((?:0x\w+,? ?)+)\}', s): tests.append((f, at, 'site', w))
body = ''.join(f' {{ static const uint32_t w[] = {{{w}}}; check("{f}", "{n}", {at}, w, sizeof w / 4); }}\n' for f, at, n, w in tests)
c = f'''#include <stdio.h>
#include <sys/mman.h>
#include "osmap.h"
static const uint32_t mem[][2] = {{{','.join(f'{{0x{a:x}u,0x{v:x}u}}' for a, v in W.items())}}};
static int bad, unseen;
static int seen(uint32_t a) {{ for (unsigned i = 0; i < sizeof mem / 8; ++i) if (mem[i][0] == a) return 1; return 0; }}
static void check(const char *f, const char *n, uint32_t t, const uint32_t *w, unsigned k)
{{
    uint32_t a = os_at(t); unsigned have = 0;
    while (have < k && seen(a + 4 * have)) ++have;
    int ok = a && have && os_same(t, w, have);
    printf("%s %-8s %-12s %x -> %x, %u of %u words\\n", ok ? "ok " : have ? "BAD" : "?? ", f, n, t, a, have, k);
    if (have && !ok) ++bad; if (have < k) ++unseen;
}}
int main(void)
{{
    if (mmap((void *)0x10000000, 0x4000000, 3, MAP_FIXED | MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == MAP_FAILED) return 2;
    for (unsigned i = 0; i < sizeof mem / 8; ++i) *(uint32_t *)mem[i][0] = mem[i][1];
{body}    printf("%d wrong, %d not in the report as a whole\\n", bad, unseen); return bad != 0;
}}'''
with tempfile.TemporaryDirectory() as d:
    open(d + '/t.c', 'w').write(c); subprocess.run(['gcc', '-m32', '-static', '-w', '-I' + src, '-o', d + '/t', d + '/t.c', src + '/osmap.c', '-Wl,-Ttext-segment=0x60000000'], check=True); sys.exit(subprocess.run([d + '/t']).returncode)
