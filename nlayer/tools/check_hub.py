#!/usr/bin/env python3
"""The hub's code runs from a copy: it may not refer to anything outside itself. check_hub.py READELF hub.o"""
import re, subprocess, sys
readelf, obj = sys.argv[1], sys.argv[-1]
out = subprocess.run([readelf, '-rW', obj], capture_output=True, text=True, check=True).stdout
part = re.search(r"'\.rel\.text\.layer_hub'(.*?)(?:Relocation section|\Z)", out, re.S)
for line in (part[1] if part else '').split('\n')[2:]:
    f = line.split()
    if len(f) >= 5 and not (f[2] in ('R_ARM_CALL', 'R_ARM_JUMP24', 'R_ARM_PC24') and f[4].startswith('layer_hub_')):
        sys.exit(f'hub.c refers to {f[4]} ({f[2]}): that does not work in its copy')
