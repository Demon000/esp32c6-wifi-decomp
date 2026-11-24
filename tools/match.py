#!/usr/bin/env python3
"""Compile the decompiled sources and compare each function with the vendor object.

A function matches when its section name, its bytes and its relocations equal
the vendor's. A relocation against a local label is compared by the label's
offset inside the function, so label numbering does not matter.
"""
import argparse
import difflib
import json
import pathlib
import re
import subprocess
import sys

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

ROOT = pathlib.Path(__file__).resolve().parents[1]
TARGETS = json.loads((ROOT / 'targets.json').read_text())


def tool(library, name):
    spec = TARGETS['toolchains'][TARGETS['libraries'][library]['toolchain']]
    return str(ROOT / spec['directory'] / (spec['prefix'] + name))


def functions(path):
    with path.open('rb') as handle:
        elf = ELFFile(handle)
        symtab = elf.get_section_by_name('.symtab')
        relocations = {}
        for section in elf.iter_sections():
            if isinstance(section, RelocationSection):
                relocations.setdefault(section['sh_info'], []).extend(section.iter_relocations())
        result = {}
        for symbol in symtab.iter_symbols():
            if symbol['st_info']['type'] != 'STT_FUNC' or not isinstance(symbol['st_shndx'], int):
                continue
            index = symbol['st_shndx']
            section = elf.get_section(index)
            start, size = symbol['st_value'], symbol['st_size']
            entries = []
            for relocation in relocations.get(index, []):
                offset = relocation['r_offset']
                if not start <= offset < start + size:
                    continue
                target = symtab.get_symbol(relocation['r_info_sym'])
                name = target.name
                if target['st_info']['type'] == 'STT_SECTION':
                    name = elf.get_section(target['st_shndx']).name
                elif name.startswith('.L') and target['st_shndx'] == index:
                    name = f'.L+{target["st_value"] - start:#x}'
                entries.append((offset - start, relocation['r_info_type'], name,
                                relocation.entry.get('r_addend', 0)))
            result[symbol.name] = {
                'section': section.name,
                'bytes': section.data()[start:start + size],
                'relocations': sorted(entries),
            }
        return result


def compile_source(source):
    library = source.parent.name
    output = ROOT / 'build' / library / (source.stem + '.o')
    output.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([tool(library, 'gcc'), *TARGETS['cflags'], '-c', str(source), '-o', str(output)],
                   cwd=ROOT, check=True)
    return output


def disassembly(library, path, function):
    text = subprocess.run([tool(library, 'objdump'), '-dr', '--no-show-raw-insn',
                           f'--disassemble={function}', str(path)],
                          capture_output=True, text=True, check=True).stdout
    lines, active = [], False
    for line in text.splitlines():
        if re.match(rf'^[0-9a-f]+ <{re.escape(function)}>:', line):
            active = True
            continue
        if line.startswith('Disassembly of section'):
            active = False
        if active and line.strip():
            line = re.sub(r'#.*$', '', line)
            line = re.sub(r'^\s*[0-9a-f]+:\s*', '', line)
            line = re.sub(r'\.L[0-9]+', '.L', re.sub(r'<[^>]*>', '', line)).strip()
            if line and not re.match(r'^[0-9a-f]+\s*:$', line):
                lines.append(line)
    return lines


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('sources', nargs='*', type=pathlib.Path)
    parser.add_argument('--diff', metavar='FUNCTION', help='print the instruction diff of one function')
    args = parser.parse_args()
    sources = [path.resolve() for path in args.sources] or sorted((ROOT / 'src').glob('*/*.c'))
    differing = 0
    for source in sources:
        library = source.parent.name
        original = ROOT / 'build' / 'orig' / library / (source.stem + '.o')
        if not original.exists():
            raise SystemExit(f'{original} is missing, run tools/setup.py')
        candidate = compile_source(source)
        theirs, ours = functions(original), functions(candidate)
        matched = 0
        for name, mine in sorted(ours.items()):
            vendor = theirs.get(name)
            if vendor is None:
                print(f'{library}/{source.stem}: {name} is not in the vendor object')
                differing += 1
                continue
            same = mine == vendor
            matched += same
            differing += not same
            detail = 'MATCH' if same else 'DIFFER'
            if not same:
                parts = [label for label in ('section', 'bytes', 'relocations') if mine[label] != vendor[label]]
                detail += ' in ' + ', '.join(parts)
            print(f'{library}/{source.stem}: {name:40} {len(vendor["bytes"]):5} bytes  {detail}')
            if args.diff == name and not same:
                sys.stdout.writelines(difflib.unified_diff(
                    [line + '\n' for line in disassembly(library, original, name)],
                    [line + '\n' for line in disassembly(library, candidate, name)],
                    'vendor', 'decompiled'))
        total_bytes = sum(len(entry['bytes']) for entry in theirs.values())
        done_bytes = sum(len(theirs[name]['bytes']) for name in ours if name in theirs and ours[name] == theirs[name])
        print(f'{library}/{source.stem}: {matched} of {len(theirs)} functions, '
              f'{done_bytes} of {total_bytes} bytes')
    return 1 if differing else 0


if __name__ == '__main__':
    sys.exit(main())
