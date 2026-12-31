#!/usr/bin/env python3
"""forkcmp.py REF OURS -- compare files unpacked by unar (-k visible:
resource fork and Finder info in AppleDouble NAME.rsrc) with ones from
macarc_test (raw NAME.rsrc, 16-byte NAME.finfo). Walks OURS."""
import os, struct, sys

def appledouble(p):
    if not os.path.exists(p):
        return b'', None
    b = open(p, 'rb').read()
    if b[:4] != b'\x00\x05\x16\x07':
        return b, None
    n = struct.unpack('>H', b[24:26])[0]
    rs, fi = b'', None
    for i in range(n):
        eid, off, ln = struct.unpack('>III', b[26 + 12 * i:38 + 12 * i])
        if eid == 2: rs = b[off:off + ln]
        if eid == 9: fi = b[off:off + 8]
    return rs, fi

ref, ours = sys.argv[1], sys.argv[2]
bad = files = 0
for root, dirs, names in os.walk(ours):
    for n in names:
        if n.endswith('.rsrc') or n.endswith('.finfo'):
            continue
        p = os.path.join(root, n)
        r = os.path.join(ref, os.path.relpath(p, ours))
        files += 1
        why = []
        if not os.path.exists(r) and not os.path.exists(r + '.rsrc'):
            why.append('missing in ref')
        else:
            # unar writes no data file when the data fork is empty
            refdata = open(r, 'rb').read() if os.path.exists(r) else b''
            if open(p, 'rb').read() != refdata: why.append('data')
            rs, fi = appledouble(r + '.rsrc')
            mine = open(p + '.rsrc', 'rb').read() if os.path.exists(p + '.rsrc') else b''
            if rs != mine: why.append('rsrc %d/%d' % (len(mine), len(rs)))
            if fi and os.path.exists(p + '.finfo') and open(p + '.finfo', 'rb').read()[:8] != fi:
                why.append('type/creator')
        if why:
            bad += 1
            print('DIFF', os.path.relpath(p, ours), ', '.join(why))
print('%d files, %d differ' % (files, bad))
sys.exit(1 if bad else 0)
