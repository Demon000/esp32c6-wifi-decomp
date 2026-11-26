#!/usr/bin/env python3
"""Insert a function into a decompiled source at its place in vendor order.

Usage: tools/insert.py <src/library/object.c> <function.c>...

Each file holds one function definition. The tool puts it after the nearest
function that precedes it in the vendor object and is already defined in the
source, or before the first defined function when none precedes it, and
replaces an existing definition of the same name.
"""
import importlib.util
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import accessors  # noqa: E402

spec = importlib.util.spec_from_file_location('trymod', ROOT / 'tools' / 'try.py')
trymod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(trymod)


def defined(source, function):
    pattern = rf'^(?![ \t])[^\n;{{}}]*\b{re.escape(function)}\s*\([^;{{]*\)\s*\{{'
    return re.search(pattern, source, re.M) is not None


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    path = pathlib.Path(sys.argv[1])
    source = path.read_text()
    original = ROOT / 'build' / 'orig' / path.parent.name / (path.stem + '.o')
    order = [name for name, _, _ in accessors.functions_in_order(original)]
    for item in sys.argv[2:]:
        text = pathlib.Path(item).read_text().strip() + '\n'
        code = re.sub(r'/\*.*?\*/|//[^\n]*|^#(?:[^\n]*\\\n)*[^\n]*', '', text, flags=re.S | re.M)
        name = next((m[1] for m in re.finditer(r'\b(\w+)\s*(?=\([^;{}]*\)\s*\{)', code) if m[1] in order), None)
        if name is None:
            raise SystemExit(f'{item}: no vendor function of {path.stem} defined')
        if defined(source, name):
            a, b = trymod.definition_span(source, name)
            source = source[:a] + text + source[b:]
            continue
        before = [n for n in order[:order.index(name)] if defined(source, n)]
        after = [n for n in order[order.index(name) + 1:] if defined(source, n)]
        if before:
            _, b = trymod.definition_span(source, before[-1])
            source = source[:b].rstrip('\n') + '\n\n' + text + '\n' + source[b:].lstrip('\n')
        elif after:
            a, _ = trymod.definition_span(source, after[0])
            source = source[:a] + text + '\n' + source[a:]
        else:
            source = source.rstrip('\n') + '\n\n' + text
    path.write_text(source)


if __name__ == '__main__':
    main()
