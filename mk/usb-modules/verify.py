"""Check every built module against the vendor kernel (plorpos-7ny.46).

usage: verify.py <work dir>   (reads out/*.ko, Module.symvers, sym/*.symvers)

For each module: vermagic must equal the vendor's, and every import must be a
vendor export with the same CRC, or an export of another module we built.
Exits 1 on any miss: such a module would refuse to load on the device.
"""
import os
import sys
from pathlib import Path

sys.path.insert(0, os.environ.get('BASEOS_TOOLS', os.path.expanduser('~/projects/plorpos/git/BaseOS/tools')))
import kernel_abi as k  # noqa: E402

work = Path(sys.argv[1])
vendor = {}
for line in (work / 'Module.symvers').read_text().splitlines():
    crc, name = line.split('\t')[:2]
    vendor[name] = int(crc, 16)
local = {}
for f in (work / 'sym').glob('*.symvers'):
    for line in f.read_text().splitlines():
        parts = line.split('\t')
        if len(parts) > 1:
            local[parts[1]] = int(parts[0], 16)
bad = 0
for ko in sorted((work / 'out').glob('*.ko')):
    sec = k.elf_sections(ko.read_bytes())
    vm = k.modinfo(sec['.modinfo']).get('vermagic')
    imports = k.modversions(sec.get('__versions', b''))
    problems = []
    if vm != '4.9.170 SMP preempt mod_unload modversions aarch64':
        problems.append(f'vermagic {vm!r}')
    for n, c in imports.items():
        if n in vendor:
            if vendor[n] != c:
                problems.append(f'{n}: CRC differs from vendor')
        elif n not in local:
            problems.append(f'{n}: not exported by the vendor kernel or another built module')
        elif local[n] != c:
            problems.append(f'{n}: CRC differs from our module')
    print(('FAIL ' if problems else 'ok   ') + ko.name, f'({len(imports)} imports)')
    for p in problems:
        print('     ', p)
    bad += bool(problems)
sys.exit(1 if bad else 0)
