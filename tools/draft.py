#!/usr/bin/env python3
"""Write Ghidra drafts and typed evidence for selected vendor objects.

Usage: tools/draft.py <library>/<object>   for example libpp/hal_mac_tx
Set GHIDRA_HOME if Ghidra is not in /opt/ghidra.
"""
import argparse
import hashlib
import json
import os
import pathlib
import re
import subprocess
import tempfile

from elftools.elf.elffile import ELFFile

import match

ROOT = pathlib.Path(__file__).resolve().parents[1]


def declarations_only(text):
    pattern = re.compile(r'^[^\n;{}]*\b(?:inline|__inline__)\b[^;{}]*\{', re.M)
    while found := pattern.search(text):
        depth = 1
        for token in re.finditer(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]', text[found.end():]):
            if token[0] == '{':
                depth += 1
            elif token[0] == '}':
                depth -= 1
            if depth == 0:
                end = found.end() + token.end()
                text = text[:found.end() - 1].rstrip() + ';' + text[end:]
                break
        else:
            raise SystemExit('Unclosed inline function in the type profile')
    return text


def fold_constants(text, library, headers, profiles):
    expressions = sorted(set(re.findall(r'(?:__alignof__|__builtin_offsetof)\s*\([^()]+\)', text)))
    varargs = '__builtin_va_list' in text
    if not expressions and not varargs:
        return text
    output = profiles / f'{library}-constants.o'
    command = [match.tool(library, 'gcc'), *match.cflags(library), '-x', 'c', '-c', '-o', str(output)]
    for path in headers:
        command.extend(['-include', str(path)])
    code = '\n'.join(f'const unsigned int draft_constant_{i} = {expression};'
                     for i, expression in enumerate(expressions))
    if varargs:
        code += '\n_Static_assert(__builtin_types_compatible_p(__builtin_va_list, void *), "va_list type");'
    subprocess.run([*command, '-'], input=code, cwd=ROOT, text=True, check=True)
    with output.open('rb') as handle:
        elf = ELFFile(handle)
        for symbol in elf.get_section_by_name('.symtab').iter_symbols():
            if symbol.name.startswith('draft_constant_'):
                number = int(symbol.name.removeprefix('draft_constant_'))
                data = elf.get_section(symbol['st_shndx']).data()
                value = int.from_bytes(data[symbol['st_value']:symbol['st_value'] + symbol['st_size']],
                                       'little' if elf.little_endian else 'big')
                text = text.replace(expressions[number], str(value))
    if varargs:
        text = 'typedef void *__builtin_va_list;\n' + text
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('objects', nargs='*')
    parser.add_argument('--inventory', type=pathlib.Path)
    parser.add_argument('--types', action='append', default=[], metavar='LIBRARY=HEADER')
    parser.add_argument('--output', type=pathlib.Path)
    args = parser.parse_args()
    objects = list(args.objects)
    index = None
    if args.inventory:
        import batch
        index = json.loads(args.inventory.read_text())
        batch.verify_inputs(index)
        objects.extend(group['object'] for group in index['groups'])
    objects = sorted(set(objects))
    if not objects:
        parser.error('select objects or an inventory')
    originals = []
    for obj in objects:
        library, name = obj.split('/')
        original = ROOT / 'build' / 'orig' / library / f'{name}.o'
        if not original.exists():
            raise SystemExit(f'{original} is missing, run tools/setup.py')
        originals.append(original)
    directory = ROOT / 'build' / 'drafts'
    directory.mkdir(parents=True, exist_ok=True)
    output = args.output.resolve() if args.output else pathlib.Path(tempfile.mkdtemp(prefix='pass-', dir=directory))
    if args.output:
        output.mkdir(parents=True, exist_ok=False)
    headers = {}
    for item in args.types:
        library, header = item.split('=', 1)
        headers.setdefault(library, []).append(pathlib.Path(header).resolve())
    profiles = output / 'types'
    profiles.mkdir()
    for library, paths in headers.items():
        command = [match.tool(library, 'gcc'), *match.cflags(library), '-E', '-P', '-x', 'c']
        for path in paths:
            command.extend(['-include', str(path)])
        command.append('-')
        text = subprocess.run(command, cwd=ROOT, input='', capture_output=True, text=True, check=True).stdout
        (profiles / f'{library}-original.h').write_text(text)
        text = fold_constants(text, library, paths, profiles)
        text = re.sub(r'\b(?:restrict|__restrict|__restrict__)\b', '', text)
        text = re.sub(r'__attribute__\s*\(\(\s*(?:deprecated|__deprecated__)\s*'
                      r'(?:\(\s*"(?:\\.|[^"\\])*"\s*\))?\s*\)\)', '', text)
        (profiles / f'{library}.h').write_text(declarations_only(text))
    inputs = {'objects': {str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest()
                          for path in originals},
              'headers': {library: {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in paths}
                          for library, paths in headers.items()},
              'compiler_flags': {library: match.cflags(library) for library in headers},
              'compilers': {library: subprocess.check_output([match.tool(library, 'gcc'), '--version'],
                                                             text=True).splitlines()[0] for library in headers},
              'profiles': {path.name: hashlib.sha256(path.read_bytes()).hexdigest()
                           for path in profiles.iterdir() if path.is_file()},
              'exporter_sha256': hashlib.sha256((ROOT / 'tools/ghidra/ExportDrafts.java').read_bytes()).hexdigest()}
    (output / 'inputs.json').write_text(json.dumps(inputs, indent=2) + '\n')
    headless = pathlib.Path(os.environ.get('GHIDRA_HOME', '/opt/ghidra')) / 'support' / 'analyzeHeadless'
    projects = ROOT / 'build' / 'ghidra'
    projects.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='batch-', dir=projects) as project:
        with (output / 'ghidra.log').open('w') as log:
            run = subprocess.run([str(headless), project, 'draft', '-import', *(str(path) for path in originals),
                                  '-processor', 'RISCV:LE:32:RV32IMC', '-scriptPath', str(ROOT / 'tools' / 'ghidra'),
                                  '-postScript', 'ExportDrafts.java', str(output), str(profiles), '-deleteProject'],
                                 stdout=log, stderr=subprocess.STDOUT)
    missing = [obj for obj in objects if not (output / f'{obj}.json').exists()]
    coverage = {}
    for original, obj in zip(originals, objects):
        report = output / f'{obj}.json'
        exported = {row['function']: row for row in json.loads(report.read_text())['functions']} if report.exists() else {}
        for name, vendor in match.functions(original).items():
            key = f'{obj}/{name}'
            if index is not None and index['functions'][key]['matched']:
                continue
            row = exported.get(name)
            coverage[key] = {'bytes': len(vendor['bytes']),
                             'status': 'missing' if row is None else 'draft' if row['completed'] else 'failed',
                             'error': None if row is None else row['error']}
    (output / 'coverage.json').write_text(json.dumps(coverage, indent=2, sort_keys=True) + '\n')
    if run.returncode or missing:
        raise SystemExit(f'Ghidra export failed for {missing}; see {output / "ghidra.log"}')
    print(output)


if __name__ == '__main__':
    main()
