#!/usr/bin/env python3
"""List the functions of the vendor objects that load or store each offset of a global.

Usage: tools/fieldrefs.py <symbol>

The tool follows each register that receives the address of the symbol
through `mv` or `addi` with a %lo relocation, and records the offsets of
the loads and stores through that register until something overwrites it.
It also records direct accesses through `symbol+N`. The result shows which
function reads which field, which helps to name the fields of a structure.
"""
import collections
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import match  # noqa: E402

ACCESS = re.compile(r'[ls][bhw]u?$')


def scan(path, symbol, found):
    text = subprocess.run([match.tool('libpp', 'objdump'), '-dr', '--no-show-raw-insn', str(path)],
                          capture_output=True, text=True).stdout
    function, bases, last = None, set(), None
    for line in text.splitlines():
        m = re.match(r'^[0-9a-f]+ <([A-Za-z_][\w.]*)>:', line)
        if m:
            function, bases, last = m[1], set(), None
            continue
        m = re.match(r'^\s+[0-9a-f]+: R_RISCV_LO12_[IS]\s+' + re.escape(symbol) + r'(?:\+0x([0-9a-f]+))?$', line)
        if m:
            offset = int(m[1], 16) if m[1] else 0
            if last and last[0] in ('mv', 'addi'):
                bases.add((last[1][0], offset))
            elif last and ACCESS.match(last[0]):
                found[offset].add(f'{path.stem}:{function}:{last[0]}')
            continue
        m = re.match(r'^\s+[0-9a-f]+:\s+(\S+)\s+(.*?)\s*(#.*)?$', line)
        if not m or 'R_RISCV' in line:
            continue
        mnem, ops = m[1], [op.strip() for op in m[2].split(',')]
        last = (mnem, ops)
        if ACCESS.match(mnem) and len(ops) == 2:
            address = re.match(r'(-?\d+)\((\w+)\)', ops[1])
            if address:
                for register, offset in bases:
                    if register == address[2]:
                        found[offset + int(address[1])].add(f'{path.stem}:{function}:{mnem}')
        if ops and mnem not in ('sw', 'sh', 'sb') and not mnem.startswith('b'):
            bases = {b for b in bases if b[0] != ops[0]}


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    found = collections.defaultdict(set)
    for path in sorted((ROOT / 'build' / 'orig').glob('*/*.o')):
        if match.TARGETS['libraries'][path.parent.name]['toolchain']:
            scan(path, sys.argv[1], found)
    for offset in sorted(found):
        print(offset, ' '.join(sorted(found[offset])))


if __name__ == '__main__':
    main()
