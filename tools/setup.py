#!/usr/bin/env python3
"""Fetch the toolchain, the ESP-IDF headers and the vendor archives, then extract the vendor objects."""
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


def setup_toolchain(name, spec):
    directory = ROOT / spec['directory']
    compiler = directory / (spec['prefix'] + 'gcc')
    if compiler.exists():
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
    for name, spec in TARGETS['toolchains'].items():
        setup_toolchain(name, spec)
    setup_idf(TARGETS['esp-idf'])
    for name, spec in TARGETS['libraries'].items():
        download(spec['url'], ROOT / 'vendor' / f'{name}.a', spec['sha256'])
        extract(name)


if __name__ == '__main__':
    main()
