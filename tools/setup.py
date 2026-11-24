#!/usr/bin/env python3
"""Fetch the toolchain, the ESP-IDF headers and the vendor archives, then extract the vendor objects."""
import argparse
import hashlib
import json
import pathlib
import shutil
import subprocess
import tarfile
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
TARGETS = json.loads((ROOT / 'targets.json').read_text())


def sha256(path):
    digest = hashlib.sha256()
    with path.open('rb') as handle:
        for block in iter(lambda: handle.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def download(url, path, expected):
    if path.exists() and sha256(path) == expected:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    partial = path.with_suffix(path.suffix + '.part')
    subprocess.run(['curl', '-fsSL', '--connect-timeout', '20', '--retry', '3',
                    '-o', str(partial), url], check=True, timeout=1800)
    actual = sha256(partial)
    if actual != expected:
        partial.unlink()
        raise SystemExit(f'{url}: SHA-256 {actual}, expected {expected}')
    partial.rename(path)


def build_gcc(name, spec, jobs):
    scratch = ROOT / 'build' / 'toolchains' / name
    scratch.mkdir(parents=True, exist_ok=True)
    archive = scratch / 'source.tar.gz'
    download(spec['url'], archive, spec['sha256'])
    source = scratch / spec['source']
    if not source.exists():
        with tarfile.open(archive) as tar:
            tar.extractall(scratch, filter='data')
    build = scratch / 'build'
    build.mkdir(exist_ok=True)
    binutils = TARGETS['toolchains'][spec['binutils']]
    prefix = ROOT / binutils['directory'] / binutils['prefix']
    configure = [str(source / 'configure'), *spec['configure'],
                 f'--prefix={ROOT / spec["directory"]}',
                 f'--with-as={prefix}as', f'--with-ld={prefix}ld']
    commands = []
    if not (build / 'Makefile').exists():
        commands.append(('configure', configure))
    commands.extend([('build', ['make', f'-j{jobs}', 'all-gcc']),
                     ('install', ['make', 'install-gcc'])])
    for step, command in commands:
        log = scratch / f'{step}.log'
        with log.open('w') as handle:
            run = subprocess.run(command, cwd=build, stdout=handle, stderr=subprocess.STDOUT)
        if run.returncode:
            raise SystemExit(f'{name}: {step} failed, see {log}')


def setup_toolchain(name, spec, jobs):
    if 'binutils' in spec:
        dependency = spec['binutils']
        setup_toolchain(dependency, TARGETS['toolchains'][dependency], jobs)
    directory = ROOT / spec['directory']
    compiler = directory / (spec['prefix'] + 'gcc')
    if compiler.exists():
        return
    if 'source' in spec:
        build_gcc(name, spec, jobs)
        print(f'toolchain {name}: {compiler}')
        return
    with tempfile.TemporaryDirectory(dir=ROOT) as scratch:
        archive = pathlib.Path(scratch) / 'toolchain.tar.xz'
        download(spec['url'], archive, spec['sha256'])
        directory.mkdir(parents=True, exist_ok=True)
        with tarfile.open(archive) as tar:
            tar.extractall(directory, filter='tar')
    print(f'toolchain {name}: {compiler}')


def git(directory, *args):
    return subprocess.run(['git', '-C', str(directory), *args], check=True, capture_output=True,
                          text=True, timeout=1800).stdout.strip()


def setup_idf(spec):
    directory = ROOT / spec['directory']
    if not (directory / '.git').exists():
        directory.mkdir(parents=True, exist_ok=True)
        git(directory, 'init', '-q')
        git(directory, 'remote', 'add', 'origin', spec['url'])
    patterns = [f'/{path}/**' for path in spec['include'] + spec['include_after']]
    git(directory, 'sparse-checkout', 'set', '--no-cone', *patterns)
    if subprocess.run(['git', '-C', str(directory), 'rev-parse', '-q', '--verify', 'HEAD'],
                      capture_output=True, text=True).stdout.strip() != spec['commit']:
        git(directory, 'fetch', '-q', '--depth', '1', '--filter=blob:none', 'origin', spec['commit'])
    git(directory, 'reset', '-q', '--hard', spec['commit'])
    if git(directory, 'rev-parse', 'HEAD') != spec['commit']:
        raise SystemExit(f'{directory}: not at {spec["commit"]}')
    patches = sorted((ROOT / spec['patches']).glob('*.patch'))
    for patch in patches:
        git(directory, 'apply', str(patch))
    print(f'esp-idf: {directory} at {spec["commit"][:8]}, {len(patches)} patches')


def extract(name):
    archive = ROOT / 'vendor' / f'{name}.a'
    target = ROOT / 'build' / 'orig' / name
    if target.exists():
        shutil.rmtree(target)
    target.mkdir(parents=True)
    ar = ROOT / TARGETS['toolchains']['esp-2022r1']['directory'] / (
        TARGETS['toolchains']['esp-2022r1']['prefix'] + 'ar')
    subprocess.run([str(ar), 'x', str(archive)], cwd=target, check=True)
    print(f'{name}: {len(list(target.glob("*.o")))} objects')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--toolchain', choices=TARGETS['toolchains'])
    parser.add_argument('--jobs', type=int, default=8)
    args = parser.parse_args()
    if args.toolchain:
        setup_toolchain(args.toolchain, TARGETS['toolchains'][args.toolchain], args.jobs)
        return
    for name, spec in TARGETS['toolchains'].items():
        setup_toolchain(name, spec, args.jobs)
    setup_idf(TARGETS['esp-idf'])
    for name, spec in TARGETS['libraries'].items():
        download(spec['url'], ROOT / 'vendor' / f'{name}.a', spec['sha256'])
        extract(name)


if __name__ == '__main__':
    main()
