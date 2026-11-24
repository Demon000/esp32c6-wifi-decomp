#!/usr/bin/env python3
"""Rank every vendor function and object by estimated decompilation effort.

The score adds instructions, conditional branches, loops (backward branches),
calls, jump tables, stack frame size and CSR accesses, with weights that favour
control flow over straight-line code. Within the ranking a function's level is
its depth in the call graph of vendor functions, so leaves come before callers.
"""
import argparse
import csv
import json
import pathlib
import re
import subprocess
import statistics

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

ROOT = pathlib.Path(__file__).resolve().parents[1]
TARGETS = json.loads((ROOT / 'targets.json').read_text())
OBJDUMP = str(ROOT / TARGETS['toolchains']['esp-2022r1']['directory'] /
              (TARGETS['toolchains']['esp-2022r1']['prefix'] + 'objdump'))
BRANCH = re.compile(r'^(beq|bne|blt|bge|bltu|bgeu|beqz|bnez|blez|bgez|bltz|bgtz|bgt|ble|bgtu|bleu)$')
WEIGHTS = {'instructions': 1, 'branches': 4, 'loops': 12, 'calls': 3, 'jump_tables': 25,
           'csr': 20, 'frame': 0.25}


def matched_functions():
    """Compile every decompiled source and return the functions that match the vendor's."""
    import sys
    sys.path.insert(0, str(ROOT / 'tools'))
    import match

    done = set()
    for source in sorted((ROOT / 'src').glob('*/*.c')):
        original = ROOT / 'build' / 'orig' / source.parent.name / (source.stem + '.o')
        if not original.exists():
            continue
        theirs = match.functions(original)
        ours = match.functions(match.compile_source(source))
        done |= {(source.parent.name, source.stem, name) for name, function in ours.items()
                 if theirs.get(name) == function}
    return done


def analyse(library, path):
    rows = {}
    ranges = {}
    with path.open('rb') as handle:
        elf = ELFFile(handle)
        symtab = elf.get_section_by_name('.symtab')
        if symtab is None:
            return rows
        relocations = {}
        for section in elf.iter_sections():
            if isinstance(section, RelocationSection):
                relocations.setdefault(section['sh_info'], []).extend(section.iter_relocations())
        for symbol in symtab.iter_symbols():
            if symbol['st_info']['type'] != 'STT_FUNC' or not isinstance(symbol['st_shndx'], int):
                continue
            index, start, size = symbol['st_shndx'], symbol['st_value'], symbol['st_size']
            calls, jump_tables = set(), 0
            for relocation in relocations.get(index, []):
                if not start <= relocation['r_offset'] < start + size:
                    continue
                target = symtab.get_symbol(relocation['r_info_sym'])
                kind = relocation['r_info_type']
                if kind in (18, 19):
                    calls.add(target.name)
                elif target['st_info']['type'] == 'STT_SECTION' and \
                        elf.get_section(target['st_shndx']).name.startswith('.rodata') and kind == 26:
                    jump_tables += 1
            rows[symbol.name] = {
                'library': library, 'object': path.stem, 'function': symbol.name, 'bytes': size,
                'section': elf.get_section(index).name, 'binding': symbol['st_info']['bind'],
                'calls': sorted(calls), 'jump_tables': jump_tables,
                'instructions': 0, 'branches': 0, 'loops': 0, 'csr': 0, 'frame': 0,
            }
            ranges.setdefault(elf.get_section(index).name, []).append((start, start + size, rows[symbol.name]))
    text = subprocess.run([OBJDUMP, '-d', '--no-show-raw-insn', str(path)],
                          capture_output=True, text=True, check=True).stdout
    section = None
    for line in text.splitlines():
        header = re.match(r'^Disassembly of section (.*):$', line)
        if header:
            section = header[1]
            continue
        match = re.match(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*)$', line)
        if not match:
            continue
        offset, mnemonic, operands = int(match[1], 16), match[2], match[3]
        for start, end, current in ranges.get(section, []):
            if not start <= offset < end:
                continue
            current['instructions'] += 1
            if BRANCH.match(mnemonic) or mnemonic == 'j':
                current['branches'] += bool(BRANCH.match(mnemonic))
                target = re.search(r'\b([0-9a-f]+) <', operands)
                if target and start <= int(target[1], 16) <= offset:
                    current['loops'] += 1
            elif mnemonic.startswith('csr'):
                current['csr'] += 1
            elif mnemonic in ('addi', 'c.addi16sp') and operands.startswith('sp,sp,-'):
                current['frame'] = max(current['frame'], int(operands.split('-')[-1]))
    return rows


REFERENCES = json.loads((ROOT / 'references' / 'references.json').read_text())
NAME_LISTS = {key: set((ROOT / 'references' / spec['names']).read_text().split())
              for key, spec in REFERENCES.items() if 'names' in spec}


def object_references(library, name):
    return sorted(key for key, spec in REFERENCES.items()
                  if f'{library}/{name}' in spec['objects'])


TIERS = [(20, 'straight-line leaf'), (60, 'small with branches'), (150, 'medium'),
         (400, 'large'), (float('inf'), 'state machine')]


def linked_functions(image):
    with image.open('rb') as handle:
        symtab = ELFFile(handle).get_section_by_name('.symtab')
        return {s.name for s in symtab.iter_symbols() if s['st_info']['type'] == 'STT_FUNC'}


def tier(score):
    return next(i for i, (limit, _) in enumerate(TIERS, 1) if score < limit)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--image', type=pathlib.Path,
                        help='firmware ELF; marks the vendor functions it links')
    args = parser.parse_args()
    linked = linked_functions(args.image) if args.image else None
    rows = {}
    for library, spec in TARGETS['libraries'].items():
        for path in sorted((ROOT / 'build' / 'orig' / library).glob('*.o')):
            for name, row in analyse(library, path).items():
                row['toolchain'] = spec['toolchain'] or 'unknown'
                rows[(library, path.stem, name)] = row
    defined = {row['function'] for row in rows.values()}
    done = matched_functions()
    by_name = {}
    for row in rows.values():
        by_name.setdefault(row['function'], row)
    level = {}

    def depth(name, stack=()):
        if name in level:
            return level[name]
        if name in stack:
            return 0
        row = by_name[name]
        inner = [depth(callee, stack + (name,)) for callee in row['calls'] if callee in by_name and callee != name]
        level[name] = 1 + max(inner, default=-1)
        return level[name]

    for row in rows.values():
        row['score'] = round(sum(WEIGHTS[key] * row[key] for key in WEIGHTS if key != 'calls') +
                             WEIGHTS['calls'] * len(row['calls']), 1)
        row['level'] = depth(row['function'])
        row['vendor_callees'] = sum(callee in defined for callee in row['calls'])
        row['matched'] = (row['library'], row['object'], row['function']) in done
        row['tier'] = tier(row['score'])
        row['linked'] = '' if linked is None else row['function'] in linked
        refs = set(object_references(row['library'], row['object']))
        refs |= {key for key, names in NAME_LISTS.items() if row['function'] in names}
        row['references'] = ' '.join(sorted(refs))
    known = {f'{r["library"]}/{r["object"]}' for r in rows.values()}
    for key, spec in REFERENCES.items():
        for entry in spec['objects']:
            if entry != '*' and entry not in known:
                print(f'warning: reference {key} names {entry}, which no vendor object provides')
    ordered = sorted(rows.values(), key=lambda r: (r['toolchain'] == 'unknown', not r['references'],
                                                   r['level'], r['score']))
    output = ROOT / 'docs'
    output.mkdir(exist_ok=True)
    fields = ['rank', 'tier', 'library', 'object', 'function', 'level', 'score', 'bytes', 'instructions',
              'branches', 'loops', 'calls', 'vendor_callees', 'jump_tables', 'csr', 'frame',
              'section', 'binding', 'toolchain', 'linked', 'references', 'matched']
    with (output / 'functions.csv').open('w', newline='') as handle:
        writer = csv.DictWriter(handle, fields)
        writer.writeheader()
        for rank, row in enumerate(ordered, 1):
            writer.writerow({**{k: row[k] for k in fields if k not in ('rank', 'calls')},
                             'rank': rank, 'calls': len(row['calls'])})
    objects = {}
    for row in rows.values():
        objects.setdefault((row['library'], row['object']), []).append(row)
    summary = []
    for (library, name), members in objects.items():
        summary.append({
            'library': library, 'object': name, 'functions': len(members),
            'bytes': sum(m['bytes'] for m in members),
            'total_score': round(sum(m['score'] for m in members)),
            'max_score': max(m['score'] for m in members),
            'median_score': statistics.median(m['score'] for m in members),
            'matched': sum(m['matched'] for m in members),
            'toolchain': members[0]['toolchain'],
            'references': ' '.join(sorted(set(object_references(library, name)) |
                                          {k for m in members for k in m['references'].split()})),
        })
    summary.sort(key=lambda s: (s['toolchain'] == 'unknown', not s['references'], s['total_score']))
    with (output / 'objects.csv').open('w', newline='') as handle:
        writer = csv.DictWriter(handle, ['rank', *summary[0]])
        writer.writeheader()
        for rank, row in enumerate(summary, 1):
            writer.writerow({'rank': rank, **row})
    lines = ['# Decompilation effort ranking', '',
             'Generated by `tools/rank.py`. functions.csv lists every function in work order:',
             'call-graph level first (leaves before their callers), then score. objects.csv',
             'orders whole objects by total score. Work with a specific reference',
             '(references/references.json) comes first. Scores are relative estimates.', '',
             '| tier | kind | score | functions | bytes | matched |' +
             (' linked functions |' if linked is not None else ''),
             '| --- | --- | --- | --- | --- | --- |' + (' --- |' if linked is not None else '')]
    low = 0
    for number, (limit, kind) in enumerate(TIERS, 1):
        members = [r for r in rows.values() if r['tier'] == number and r['toolchain'] != 'unknown']
        bound = f'{low:g} to {limit:g}' if limit != float('inf') else f'{low:g} and over'
        line = (f'| {number} | {kind} | {bound} | {len(members)} | {sum(m["bytes"] for m in members)} | '
                f'{sum(m["matched"] for m in members)} |')
        if linked is not None:
            line += f' {sum(bool(m["linked"]) for m in members)} |'
        lines.append(line)
        low = limit
    unknown = [r for r in rows.values() if r['toolchain'] == 'unknown']
    lines += ['', f'{len(unknown)} functions ({sum(r["bytes"] for r in unknown)} bytes) come from objects '
              'whose compiler is not set up, and are ranked last.', '',
              '## Objects in work order', '',
              '| rank | object | functions | bytes | total score | matched | references |',
              '| --- | --- | --- | --- | --- | --- | --- |']
    for rank, row in enumerate(summary, 1):
        lines.append(f'| {rank} | {row["library"]}/{row["object"]} | {row["functions"]} | {row["bytes"]} | '
                     f'{row["total_score"]} | {row["matched"]} | {row["references"]} |')
    (output / 'ranking.md').write_text('\n'.join(lines) + '\n')
    total = len(rows)
    print(f'{total} functions in {len(objects)} objects, {sum(r["matched"] for r in rows.values())} matched')
    print('levels:', dict(sorted(collections_count(r['level'] for r in rows.values()).items())))


def collections_count(values):
    counts = {}
    for value in values:
        counts[value] = counts.get(value, 0) + 1
    return counts


if __name__ == '__main__':
    main()
