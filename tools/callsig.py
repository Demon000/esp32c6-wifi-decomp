#!/usr/bin/env python3
"""Estimate how callers in the vendor objects use a function.

Usage: tools/callsig.py <function>... [--library NAME]

For every call to the function in the vendor objects, look back from the
call through the same basic block for writes to a0 to a7 that nothing reads
before the call, and look forward for a read of a0 before a write. Print the
argument counts seen and how many callers use the result. A tail call, a
label or another call ends the search, so the counts are lower bounds.
"""
import argparse
import collections
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import match  # noqa: E402

LINE = re.compile(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*?)\s*(#.*)?$')


def listing(library, path):
    text = subprocess.run([match.tool('libpp', 'objdump'), '-dr', '--no-show-raw-insn', str(path)],
                          capture_output=True, text=True).stdout
    insns = []
    for line in text.splitlines():
        reloc = re.match(r'^\s+[0-9a-f]+: (R_RISCV_\w+)\s+(\S+)', line)
        if reloc:
            if insns and reloc[1] != 'R_RISCV_RELAX':
                insns[-1]['relocs'].append((reloc[1], reloc[2]))
            continue
        if re.match(r'^[0-9a-f]+ <.*>:$', line) or line.startswith('Disassembly'):
            insns.append({'mnem': 'LABEL', 'ops': [], 'relocs': []})
            continue
        m = LINE.match(line)
        if m:
            ops = [o.strip() for o in m[3].split(',')] if m[3] else []
            insns.append({'mnem': m[2], 'ops': ops, 'relocs': []})
    return insns


def regs_read(insn):
    mnem, ops = insn['mnem'], insn['ops']
    if mnem in ('sw', 'sh', 'sb') or mnem.startswith('b'):
        sources = ops
    else:
        sources = ops[1:]
    found = set()
    for op in sources:
        for r in re.findall(r'\b(a[0-7])\b', op):
            found.add(r)
    return found


def reg_written(insn):
    mnem, ops = insn['mnem'], insn['ops']
    if not ops or mnem in ('sw', 'sh', 'sb', 'j', 'jr', 'ret') or mnem.startswith('b'):
        return None
    return ops[0] if re.match(r'^a[0-7]$', ops[0]) else None


def analyse(insns, index):
    written, seen_read = set(), set()
    for insn in reversed(insns[:index]):
        if insn['mnem'] in ('LABEL', 'jalr', 'jr', 'j', 'ret') or insn['mnem'].startswith('b'):
            break
        target = reg_written(insn)
        if target and target not in seen_read:
            written.add(target)
        seen_read |= regs_read(insn)
    nargs = 0
    while f'a{nargs}' in written:
        nargs += 1
    uses = None
    tail = insns[index + 1]['mnem'] == 'jr'
    for insn in insns[index + 2:]:
        if insn['mnem'] == 'LABEL':
            break
        if 'a0' in regs_read(insn):
            uses = True
            break
        if reg_written(insn) == 'a0' or insn['mnem'] in ('jalr', 'ret', 'j'):
            uses = insn['mnem'] == 'ret' and None
            break
    return nargs, uses, tail


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('functions', nargs='+')
    args = parser.parse_args()
    wanted = set(args.functions)
    counts = {f: collections.Counter() for f in wanted}
    results = {f: collections.Counter() for f in wanted}
    for archive in sorted((ROOT / 'build' / 'orig').iterdir()):
        library = archive.name
        for path in sorted(archive.glob('*.o')):
            insns = listing(library, path)
            for i, insn in enumerate(insns):
                for kind, target in insn['relocs']:
                    if kind == 'R_RISCV_CALL' and target in wanted:
                        nargs, uses, tail = analyse(insns, i)
                        counts[target][nargs] += 1
                        results[target]['tail' if tail else 'used' if uses else 'unused'] += 1
    for f in args.functions:
        print(f'{f}: arguments {dict(sorted(counts[f].items()))}, result {dict(results[f])}')


if __name__ == '__main__':
    main()
