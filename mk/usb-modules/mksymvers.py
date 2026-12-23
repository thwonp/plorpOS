"""Recover Module.symvers and kernel.config from a BaseOS H700 boot image.

usage: mksymvers.py <p4.img> <vendor.ko>...   (run in the output directory)

Uses BaseOS's tools/kernel_abi.py (checkout path in $BASEOS_TOOLS, default
~/projects/plorpos/git/BaseOS/tools). The vendor modules supply known CRCs, which is
how the recovered export table is validated.
"""
import gzip
import os
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, os.environ.get('BASEOS_TOOLS', os.path.expanduser('~/projects/plorpos/git/BaseOS/tools')))
import kernel_abi as k  # noqa: E402

img = Path(sys.argv[1]).read_bytes()
fields = struct.unpack_from('<8I', img, 8)
size, page = fields[0], fields[7]
raw = img[page:page + size]
kernel = zlib.decompressobj(31).decompress(raw) if raw[:2] == b'\x1f\x8b' else raw
assert kernel[56:60] == b'ARMd', 'not an arm64 Image'
known = {}
for ko in sys.argv[2:]:
    known.update(k.modversions(k.elf_sections(Path(ko).read_bytes()).get('__versions', b'')))
exports = k.exported_crcs(kernel, known)
Path('Module.symvers').write_text(''.join(
    f'0x{c:08x}\t{n}\tvmlinux\tEXPORT_SYMBOL\n' for n, c in sorted(exports.items())))
start = kernel.index(b'IKCFG_ST') + 8
Path('kernel.config').write_bytes(gzip.decompress(kernel[start:kernel.index(b'IKCFG_ED', start)]))
print(len(exports), 'exports recovered;', len(known), 'CRCs known from vendor modules')
