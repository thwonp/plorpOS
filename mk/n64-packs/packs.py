#!/usr/bin/env python3
"""packs.py merge LISTS OUT [N]          every key of LISTS/*.keys once, in files of N (400) lines: OUT/part-<i>.keys
packs.py make LISTS CACHE OUT         OUT/<game>.pack for each list, from CACHE/packs.map and CACHE/gl-program-*.bin
packs.py check LISTS CACHE PACKS      after a core update: are the hashes in CACHE/packs.map in PACKS already?"""
import sys, os, glob, lzma, struct
def lines(f): return [' '.join(l.split()) for l in open(f) if len(l.split()) == 5]
def mapped(cache):
    keys, own = {}, set()
    for l in open(cache + '/packs.map'):
        h, _, k = l.strip().partition(' ')
        if k == '-': own.add(h)
        else: keys.setdefault(k, set()).add(h)
    return keys, own
def entries(f):
    raw = lzma.decompress(open(f, 'rb').read()); at = 0
    while at < len(raw):
        k, n = struct.unpack_from('<QI', raw, at); at += 12 + n; yield '%016x' % k
a = sys.argv[1:]
if len(a) < 3: sys.exit(__doc__)
lists = sorted(glob.glob(a[1] + '/*.keys'))
if a[0] == 'merge':
    n = int(a[3]) if len(a) > 3 else 400; u = sorted({l for f in lists for l in lines(f)}); os.makedirs(a[2], exist_ok=True)
    for i in range(0, len(u), n): open(f'{a[2]}/part-{i//n}.keys', 'w').write('\n'.join(u[i:i+n]) + '\n')
    print(len(lists), 'lists,', len(u), 'keys,', (len(u) + n - 1) // n, 'parts')
elif a[0] == 'make':
    keys, own = mapped(a[2]); os.makedirs(a[3], exist_ok=True); total = 0;
    # The renderer's own small programs, some first asked for in play: whatever small the cache has.
    own |= {os.path.basename(p)[11:-4] for p in glob.glob(a[2] + '/gl-program-*.bin') if os.path.getsize(p) < 20000}
    unmapped = set(); unbuilt = set()
    flt = [{'id': lzma.FILTER_LZMA1, 'preset': 9 | lzma.PRESET_EXTREME, 'dict_size': 1 << 22}]
    for f in lists:
        want = set(own)
        for l in lines(f): want |= keys.get(l, set()); unmapped |= set() if l in keys else {l}
        raw = b''
        for h in sorted(want):
            p = f'{a[2]}/gl-program-{h}.bin'
            if not os.path.exists(p): unbuilt.add(h); continue
            b = open(p, 'rb').read(); raw += struct.pack('<QI', int(h, 16), len(b)) + b
        if not raw: continue
        z = lzma.compress(raw, format=lzma.FORMAT_ALONE, filters=flt); z = z[:5] + struct.pack('<Q', len(raw)) + z[13:]
        open(f'{a[3]}/{os.path.basename(f)[:-5]}.pack', 'wb').write(z); total += len(z)
    print(len(glob.glob(a[3] + '/*.pack')), 'packs,', total, 'bytes;', len(unmapped), 'keys never asked for,', len(unbuilt), 'programs not built (both should be 0)')
elif a[0] == 'check':
    keys, own = mapped(a[2]); have = {h for f in glob.glob(a[3] + '/*.pack') for h in entries(f)}; used = own | {h for s in keys.values() for h in s}
    print(len(used & have), 'of', len(used), 'hashes are in the packs already')
