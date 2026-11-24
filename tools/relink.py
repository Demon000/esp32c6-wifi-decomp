#!/usr/bin/env python3
"""Relink an ESP-IDF firmware with decompiled objects in place of the vendor's.

Takes the firmware's own link command from its build directory, links it once
with the vendor archives as a control and once with copies in which matched
objects replace the vendor members, and compares every allocated section and
every symbol of the two images. The control must reproduce the existing ELF,
so a stale build cannot pass for a match.
"""
import argparse
import hashlib
import json
import pathlib
import shlex
import shutil
import subprocess
import sys

from elftools.elf.elffile import ELFFile

ROOT = pathlib.Path(__file__).resolve().parents[1]
TARGETS = json.loads((ROOT / 'targets.json').read_text())
sys.path.insert(0, str(ROOT / 'tools'))
import match  # noqa: E402


def image(path):
    with path.open('rb') as handle:
        elf = ELFFile(handle)
        sections = [(s.name, s['sh_addr'], s['sh_size'], b'' if s['sh_type'] == 'SHT_NOBITS' else s.data())
                    for s in elf.iter_sections() if s['sh_flags'] & 0x2]
        symtab = elf.get_section_by_name('.symtab')
        symbols = sorted((s.name, s['st_value'], s['st_size']) for s in symtab.iter_symbols() if s.name)
        return sections, symbols


def compare_images(a, b):
    first, second = image(a), image(b)
    problems = []
    names = {s[0] for s in first[0]} | {s[0] for s in second[0]}
    by_a = {s[0]: s for s in first[0]}
    by_b = {s[0]: s for s in second[0]}
    for name in sorted(names):
        if by_a.get(name) != by_b.get(name):
            problems.append(f'section {name} differs')
    if first[1] != second[1]:
        moved = sorted(set(first[1]) ^ set(second[1]))
        problems.append(f'{len(moved)} symbol entries differ, first {moved[:4]}')
    return problems


def link_command(build, target):
    lines = subprocess.run(['ninja', '-C', str(build), '-t', 'commands', target],
                           capture_output=True, text=True, check=True).stdout.splitlines()
    return lines[-1]


def relink(command, build, target, output, archives):
    tokens = shlex.split(command)
    replaced = set()
    for index, token in enumerate(tokens):
        for library, path in archives.items():
            if token.endswith(f'/{library}.a') or token == f'{library}.a':
                tokens[index] = str(path)
                replaced.add(library)
        if token.startswith('-Wl,--Map='):
            tokens[index] = f'-Wl,--Map={output.with_suffix(".map")}'
    for index, token in enumerate(tokens[:-1]):
        if token == '-o' and tokens[index + 1] == target:
            tokens[index + 1] = str(output)
    missing = set(archives) - replaced
    if missing:
        raise SystemExit(f'the link command does not name {", ".join(sorted(missing))}')
    subprocess.run(['bash', '-c', ' '.join(shlex.quote(t) if t not in (':', '&&') else t for t in tokens)],
                   cwd=build, check=True)


def linked_archives(command):
    found = {}
    for token in shlex.split(command):
        for library in TARGETS['libraries']:
            if token.endswith(f'/{library}.a'):
                found[library] = pathlib.Path(token)
    return found


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--build', type=pathlib.Path, required=True, help='ESP-IDF build directory')
    parser.add_argument('--target', required=True, help='ELF target in that build, such as app.elf')
    parser.add_argument('objects', nargs='*', help='library/object pairs; default: every matched object')
    args = parser.parse_args()
    build = args.build.resolve()
    command = link_command(build, args.target)
    used = linked_archives(command)

    objects = args.objects
    if not objects:
        for source in sorted((ROOT / 'src').glob('*/*.c')):
            library, name = source.parent.name, source.stem
            candidate = match.compile_source(source)
            original = ROOT / 'build' / 'orig' / library / f'{name}.o'
            if set(match.functions(original)) <= set(match.functions(candidate)) and \
                    not match.compare_objects(original, candidate):
                objects.append(f'{library}/{name}')
    if not objects:
        raise SystemExit('no object matches completely yet')

    work = ROOT / 'build' / 'relink'
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    ar = match.tool('libpp', 'ar')
    spliced = {}
    for entry in objects:
        library, name = entry.split('/')
        if library not in used:
            raise SystemExit(f'{args.target} does not link {library}')
        vendor = ROOT / 'vendor' / f'{library}.a'
        if hashlib.sha256(used[library].read_bytes()).digest() != hashlib.sha256(vendor.read_bytes()).digest():
            raise SystemExit(f'{used[library]} is not the pinned {library}.a')
        if library not in spliced:
            spliced[library] = work / f'{library}.a'
            shutil.copy2(vendor, spliced[library])
        before = subprocess.run([ar, 't', str(spliced[library])], capture_output=True, text=True).stdout
        match.compile_source(ROOT / 'src' / library / f'{name}.c')
        subprocess.run([ar, 'r', str(spliced[library]), str(ROOT / 'build' / library / f'{name}.o')], check=True)
        after = subprocess.run([ar, 't', str(spliced[library])], capture_output=True, text=True).stdout
        if before != after:
            raise SystemExit(f'replacing {name}.o changed the member order of {library}.a')

    control = work / 'control.elf'
    relink(command, build, args.target, control, {lib: ROOT / 'vendor' / f'{lib}.a' for lib in spliced})
    problems = compare_images(build / args.target, control)
    if problems:
        print('control link does not reproduce the existing ELF; rebuild the firmware first')
        for problem in problems:
            print(f'    {problem}')
        return 1
    candidate = work / 'decompiled.elf'
    relink(command, build, args.target, candidate, spliced)
    problems = compare_images(control, candidate)
    print(f'{", ".join(objects)}: relinked image ' + ('MATCH' if not problems else 'DIFFER'))
    for problem in problems:
        print(f'    {problem}')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
