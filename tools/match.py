#!/usr/bin/env python3
"""Compile the decompiled sources and compare each function with the vendor object.

A function matches when its section name, its bytes and its relocations equal
the vendor's. A relocation against a local label is compared by the label's
offset inside the function, and one against a section anchor in another
section by that section's name, so label numbering does not matter. GCC
numbers local statics such as __func__, __FUNCTION__ and CSWTCH, and their
sections, across the whole file, so a single function is compared without
that number. A string literal sits in the merged string section of the
first function that uses it, so a reference to one is compared by the
string itself. The whole-object comparison checks names and layout.
"""
import argparse
import difflib
import json
import os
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
    if name != 'gcc' and 'binutils' in spec:
        spec = TARGETS['toolchains'][spec['binutils']]
    return str(ROOT / spec['directory'] / (spec['prefix'] + name))


def unnumbered(section):
    return re.sub(r'^(\.(?:rodata|data|bss)\.[A-Za-z_]\w*)\.\d+$', r'\1', section)


def merged_string(elf, target, addend):
    """The string a relocation points to in a mergeable string section, or None."""
    if not isinstance(target['st_shndx'], int):
        return None
    section = elf.get_section(target['st_shndx'])
    if section['sh_flags'] & 0x30 != 0x30:
        return None
    where = (0 if target['st_info']['type'] == 'STT_SECTION' else target['st_value']) + addend
    data = section.data()
    end = data.find(b'\0', where)
    return data[where:end if end >= 0 else len(data)]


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
                addend = relocation.entry.get('r_addend', 0)
                text = merged_string(elf, target, addend)
                if text is not None:
                    entries.append((offset - start, relocation['r_info_type'], f'str:{text!r}', 0))
                    continue
                if target['st_info']['type'] == 'STT_SECTION':
                    name = unnumbered(elf.get_section(target['st_shndx']).name)
                elif target['st_info']['bind'] == 'STB_LOCAL' and target['st_info']['type'] == 'STT_OBJECT':
                    name = re.sub(r'\.\d+$', '', name)
                elif name.startswith('.L') and target['st_shndx'] == index:
                    name = f'.L+{target["st_value"] - start:#x}'
                elif name.startswith('.L') and isinstance(target['st_shndx'], int):
                    where = unnumbered(elf.get_section(target['st_shndx']).name)
                    name = f'.L@{where}+{target["st_value"]:#x}'
                entries.append((offset - start, relocation['r_info_type'], name, addend))
            result[symbol.name] = {
                'section': section.name,
                'bytes': section.data()[start:start + size],
                'relocations': sorted(entries),
            }
        return result


def object_layout(path):
    """Sections in file order, relocations per section and the linkable symbols."""
    with path.open('rb') as handle:
        elf = ELFFile(handle)
        symtab = elf.get_section_by_name('.symtab')
        sections, relocations = [], {}
        for section in elf.iter_sections():
            kind = section['sh_type']
            if kind in ('SHT_NULL', 'SHT_SYMTAB', 'SHT_STRTAB'):
                continue
            if isinstance(section, RelocationSection):
                target = elf.get_section(section['sh_info']).name
                entries = []
                for relocation in section.iter_relocations():
                    symbol = symtab.get_symbol(relocation['r_info_sym'])
                    name = symbol.name
                    if symbol['st_info']['type'] == 'STT_SECTION':
                        name = elf.get_section(symbol['st_shndx']).name
                    elif name.startswith('.L'):
                        name = f'.L@{elf.get_section(symbol["st_shndx"]).name}+{symbol["st_value"]:#x}'
                    entries.append((relocation['r_offset'], relocation['r_info_type'], name,
                                    relocation.entry.get('r_addend', 0)))
                relocations[target] = entries
                continue
            data = b'' if kind == 'SHT_NOBITS' else section.data()
            sections.append((section.name, kind, section['sh_flags'], section['sh_addralign'],
                             section['sh_entsize'], section['sh_size'], data))
        symbols = set()
        for symbol in symtab.iter_symbols():
            kind = symbol['st_info']['type']
            if kind in ('STT_FILE', 'STT_SECTION') or not symbol.name or symbol.name.startswith('.L'):
                continue
            index = symbol['st_shndx']
            where = elf.get_section(index).name if isinstance(index, int) else index
            symbols.add((symbol.name, kind, symbol['st_info']['bind'], symbol['st_other']['visibility'],
                         where, symbol['st_value'], symbol['st_size']))
        return sections, relocations, symbols


def compare_objects(original, candidate):
    theirs, ours = object_layout(original), object_layout(candidate)
    problems = []
    their_names = [s[0] for s in theirs[0]]
    our_names = [s[0] for s in ours[0]]
    if their_names != our_names:
        problems.append(f'section order: vendor {their_names}, decompiled {our_names}')
    ours_by_name = {s[0]: s for s in ours[0]}
    labels = ('type', 'flags', 'alignment', 'entry size', 'size', 'contents')
    for section in theirs[0]:
        mine = ours_by_name.get(section[0])
        if mine is None:
            continue
        for label, a, b in zip(labels, section[1:], mine[1:]):
            if a != b:
                problems.append(f'{section[0]}: {label} differs')
    for name in sorted(set(theirs[1]) | set(ours[1])):
        if theirs[1].get(name) != ours[1].get(name):
            problems.append(f'relocations of {name} differ')
    for symbol in sorted(theirs[2] - ours[2]):
        problems.append(f'symbol only in the vendor object: {symbol}')
    for symbol in sorted(ours[2] - theirs[2]):
        problems.append(f'symbol only in the decompiled object: {symbol}')
    return problems


def cflags(library=None):
    idf = TARGETS['esp-idf']
    root = pathlib.Path(idf['directory'])
    flags = TARGETS['libraries'].get(library, {}).get('cflags', TARGETS['cflags'])
    return ([*flags, *(f'-I{root / path}' for path in idf['include'])]
            + [flag for path in idf['include_after'] for flag in ('-idirafter', str(root / path))])


def compile_source(source, output=None):
    library = source.parent.name
    output = output or ROOT / 'build' / library / (source.stem + '.o')
    output.parent.mkdir(parents=True, exist_ok=True)
    extra = os.environ.get('MATCH_EXTRA_CFLAGS', '').split()
    subprocess.run([tool(library, 'gcc'), *cflags(library), *extra, '-c', str(source), '-o', str(output)],
                   cwd=ROOT, check=True)
    postprocess = TARGETS['postprocess'] + TARGETS['libraries'].get(library, {}).get('postprocess', [])
    subprocess.run([tool(library, 'objcopy'), *postprocess, str(output)], check=True)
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
        if set(theirs) <= set(ours):
            problems = compare_objects(original, candidate)
            differing += bool(problems)
            identical = original.read_bytes() == candidate.read_bytes()
            print(f'{library}/{source.stem}: object ' + ('MATCH' if not problems else 'DIFFER') +
                  (', file byte-identical' if identical else ''))
            for problem in problems:
                print(f'    {problem}')
    return 1 if differing else 0


if __name__ == '__main__':
    sys.exit(main())
