#!/usr/bin/env python3
"""Try alternative bodies for one function without touching the source.

Usage: tools/try.py [--diff] <source.c> <function> <variant file>...
Each variant file holds a full replacement definition of the function. The
script compiles the source with each variant in place of the current
definition and reports which ones match the vendor object. With --diff it
also prints the instruction diff of each variant that differs.
"""
import difflib
import pathlib
import atexit
import re
import shutil
import sys
import tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import match  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[1]


def definition_span(text, function):
    pattern = re.compile(rf'^(?![ \t])[^\n;{{}}]*\b{re.escape(function)}\s*\([^;{{]*\)\s*\{{', re.M)
    found = pattern.search(text)
    if not found:
        raise SystemExit(f'no definition of {function}')
    depth, index = 0, found.end() - 1
    while True:
        depth += {'{': 1, '}': -1}.get(text[index], 0)
        index += 1
        if depth == 0:
            return found.start(), index


def main():
    arguments = sys.argv[1:]
    show_diff = '--diff' in arguments
    if show_diff:
        arguments.remove('--diff')
    source, function, variants = pathlib.Path(arguments[0]).resolve(), arguments[1], arguments[2:]
    text = source.read_text()
    start, end = definition_span(text, function)
    library = source.parent.name
    original = ROOT / 'build' / 'orig' / library / f'{source.stem}.o'
    vendor = match.functions(original)[function]
    (ROOT / 'build' / 'try').mkdir(parents=True, exist_ok=True)
    scratch = pathlib.Path(tempfile.mkdtemp(dir=ROOT / 'build' / 'try'))
    atexit.register(shutil.rmtree, scratch, True)
    work = scratch / library
    work.mkdir()
    for variant in variants:
        trial = work / f'{source.stem}.c'
        trial.write_text(text[:start] + pathlib.Path(variant).read_text().strip() + text[end:])
        try:
            candidate = match.compile_source(trial, work / f'{source.stem}.o')
        except Exception as error:
            print(f'{variant}: does not compile ({error})')
            continue
        mine = match.functions(candidate).get(function)
        print(f'{variant}: ' + ('MATCH' if mine == vendor else 'differ'))
        if show_diff and mine != vendor:
            sys.stdout.writelines(difflib.unified_diff(
                [line + '\n' for line in match.disassembly(library, original, function)],
                [line + '\n' for line in match.disassembly(library, candidate, function)],
                'vendor', variant, n=1))


if __name__ == '__main__':
    main()
