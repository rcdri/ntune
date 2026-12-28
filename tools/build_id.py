#!/usr/bin/env python3
"""Write build_id.h: a 64-hex-character hash of the sources (the resident slot key)."""
import hashlib, sys
h = hashlib.sha256()
for p in sorted(sys.argv[2:]):
    h.update(open(p, 'rb').read())
open(sys.argv[1], 'w').write('#define NTUNE_BUILD_ID "%s"\n' % h.hexdigest())
