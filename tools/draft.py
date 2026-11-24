#!/usr/bin/env python3
"""Write a Ghidra pseudo-C draft of one vendor object to build/drafts/.

Usage: tools/draft.py <library>/<object>   for example libpp/hal_mac_tx
Set GHIDRA_HOME if Ghidra is not in /opt/ghidra.
"""
import os
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]


def main():
    if len(sys.argv) != 2 or '/' not in sys.argv[1]:
        raise SystemExit(__doc__)
    library, name = sys.argv[1].split('/')
    original = ROOT / 'build' / 'orig' / library / f'{name}.o'
    if not original.exists():
        raise SystemExit(f'{original} is missing, run tools/setup.py')
    headless = pathlib.Path(os.environ.get('GHIDRA_HOME', '/opt/ghidra')) / 'support' / 'analyzeHeadless'
    project = ROOT / 'build' / 'ghidra' / f'{library}-{name}'
    if project.exists():
        shutil.rmtree(project)
    project.mkdir(parents=True)
    output = ROOT / 'build' / 'drafts' / library / f'{name}.c'
    subprocess.run([str(headless), str(project), 'draft', '-import', str(original),
                    '-processor', 'RISCV:LE:32:RV32IMC', '-scriptPath', str(ROOT / 'tools' / 'ghidra'),
                    '-postScript', 'ExportDrafts.java', str(output), '-deleteProject'],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    shutil.rmtree(project, ignore_errors=True)
    print(output)


if __name__ == '__main__':
    main()
