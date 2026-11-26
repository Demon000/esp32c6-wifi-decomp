#!/usr/bin/env python3
"""Inventory dependency groups and check bounded candidates without editing accepted sources."""
import argparse
import collections
import contextlib
import fcntl
import hashlib
import json
import pathlib
import shutil
import os
import subprocess
import tempfile

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

import match
import rank

ROOT = pathlib.Path(__file__).resolve().parents[1]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def save(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + '.tmp')
    temporary.write_text(json.dumps(value, indent=2, sort_keys=True) + '\n')
    temporary.replace(path)


def load_state(path):
    return json.loads(path.read_text()) if path.exists() else {'functions': {}}


@contextlib.contextmanager
def locked_state(path):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.with_suffix(path.suffix + '.lock').open('w') as handle:
        fcntl.flock(handle, fcntl.LOCK_EX)
        yield load_state(path)


def verify_inputs(inventory):
    current = sorted(str(path.relative_to(ROOT)) for path in (ROOT / 'src').glob('*/*.c'))
    if current != sorted(inventory['sources']):
        raise SystemExit('Source set changed; regenerate the validated inventory')
    for name, expected in inventory['hashes'].items():
        path = ROOT / name
        if not path.is_file() or digest(path) != expected:
            raise SystemExit(f'{name} changed; regenerate the validated inventory')


def references(path):
    with path.open('rb') as handle:
        elf = ELFFile(handle)
        symbols = elf.get_section_by_name('.symtab')
        if symbols is None:
            return {}, []
        spans = collections.defaultdict(list)
        result = {}
        tables = []
        for symbol in symbols.iter_symbols():
            if symbol['st_info']['type'] == 'STT_FUNC' and isinstance(symbol['st_shndx'], int):
                start = symbol['st_value']
                spans[symbol['st_shndx']].append((start, start + symbol['st_size'], symbol.name))
                result[symbol.name] = {'data': set(), 'functions': set()}
        for section in elf.iter_sections():
            if not isinstance(section, RelocationSection):
                continue
            for relocation in section.iter_relocations():
                if relocation['r_info_type'] in (18, 19, 51):
                    continue
                target = symbols.get_symbol(relocation['r_info_sym'])
                if not target.name:
                    continue
                addend = relocation.entry.get('r_addend', 0)
                if not elf.get_section(section['sh_info'])['sh_flags'] & 4 and relocation['r_info_type'] == 1:
                    tables.append({'section': elf.get_section(section['sh_info']).name,
                                   'offset': relocation['r_offset'], 'target': target.name, 'addend': addend})
                if target['st_info']['type'] == 'STT_FUNC':
                    for start, end, function in spans[section['sh_info']]:
                        if start <= relocation['r_offset'] < end:
                            result[function]['functions'].add(target.name)
                    continue
                index = target['st_shndx']
                if isinstance(index, int):
                    target_section = elf.get_section(index)
                    if target_section['sh_flags'] & 4:
                        continue
                    if target['st_info']['bind'] == 'STB_LOCAL':
                        name = f'{path.parent.name}/{path.stem}:@{target_section.name}'
                        addend += target['st_value']
                    else:
                        name = target.name
                elif index == 'SHN_UNDEF':
                    name = target.name
                else:
                    continue
                for start, end, function in spans[section['sh_info']]:
                    if start <= relocation['r_offset'] < end:
                        result[function]['data'].add((name, addend))
        return result, tables


def resolve(name, obj, names, functions):
    candidates = names.get(name, [])
    local = [target for target in candidates if target.rsplit('/', 1)[0] == obj]
    return local or [target for target in candidates if functions[target]['binding'] != 'STB_LOCAL']


def inventory(args):
    baseline_path = args.baseline or validate_sources()
    baseline = json.loads(baseline_path.read_text())
    verify_inputs(baseline)
    if baseline['failures']:
        raise SystemExit('The baseline contains failed checks')
    state = load_state(args.state)['functions']
    functions, objects = {}, {}
    names = collections.defaultdict(list)
    for library in match.TARGETS['libraries']:
        for path in sorted((ROOT / 'build' / 'orig' / library).glob('*.o')):
            obj = f'{library}/{path.stem}'
            rows = rank.analyse(library, path)
            refs, tables = references(path)
            checked = baseline['results']['after'].get(obj, {})
            objects[obj] = {'vendor_sha256': digest(path), 'whole': checked.get('whole', False),
                            'callback_tables': tables}
            for name, row in rows.items():
                key = f'{obj}/{name}'
                known = state.get(key, {})
                attempts = known.get('attempts')
                additional = known.get('additional_trials')
                row['matched'] = name in checked.get('matching', [])
                row['status'] = ('matched' if row['matched'] else 'parked' if known.get('blocker') else
                                 'exhausted' if (attempts is not None and attempts >= 3 or
                                                 attempts is None and additional and
                                                 additional['attempts'] >= additional['limit']) else
                                 'ready' if attempts is not None or additional else 'untriaged')
                row['attempts'] = attempts
                if additional:
                    row['additional_trials'] = additional
                row['blocker'] = known.get('blocker')
                row['evidence'] = known.get('evidence')
                row['data'] = [{'symbol': target, 'addend': addend}
                               for target, addend in sorted(refs[name]['data'])]
                row['callers'] = []
                row['referrers'] = []
                row['function_references'] = sorted(refs[name]['functions'])
                row['score'] = round(sum(rank.WEIGHTS[k] * row[k] for k in rank.WEIGHTS if k != 'calls') +
                                     rank.WEIGHTS['calls'] * len(row['calls']), 1)
                functions[key] = row
                names[name].append(key)
    for key, row in functions.items():
        row['callees'], row['external_calls'], row['ambiguous_calls'] = [], [], {}
        obj = key.rsplit('/', 1)[0]
        for name in row['calls']:
            candidates = resolve(name, obj, names, functions)
            if len(candidates) == 1:
                row['callees'].append(candidates[0])
                functions[candidates[0]]['callers'].append(key)
            elif candidates:
                row['ambiguous_calls'][name] = candidates
            else:
                row['external_calls'].append(name)
        addressed = set(row['function_references']) | {reference['symbol'] for reference in row['data']
                                                       if names.get(reference['symbol'])}
        row['function_references'] = {name: resolve(name, obj, names, functions) for name in sorted(addressed)}
        for targets in row['function_references'].values():
            if len(targets) == 1:
                functions[targets[0]]['referrers'].append(key)
        row['data'] = [reference for reference in row['data'] if not names.get(reference['symbol'])]
    for obj, row in objects.items():
        row['callback_tables'] = [table for table in row['callback_tables'] if names.get(table['target'])]
        for table in row['callback_tables']:
            table['targets'] = resolve(table['target'], obj, names, functions)
    users = collections.defaultdict(set)
    for key, row in functions.items():
        for reference in row['data']:
            users[reference['symbol']].add(key.rsplit('/', 1)[0])
    groups = []
    for obj in objects:
        pending = [key for key, row in functions.items()
                   if key.rsplit('/', 1)[0] == obj and not row['matched']]
        if not pending:
            continue
        related = collections.Counter()
        for key in pending:
            row = functions[key]
            addressed = [target for targets in row['function_references'].values() if len(targets) == 1 for target in targets]
            for target in row['callers'] + row['callees'] + row['referrers'] + addressed:
                related[target.rsplit('/', 1)[0]] += 2
        for table in objects[obj]['callback_tables']:
            if len(table['targets']) == 1:
                related[table['targets'][0].rsplit('/', 1)[0]] += 2
        symbols = {reference['symbol'] for key in pending for reference in functions[key]['data']}
        for symbol in sorted(symbols):
            neighbors = users[symbol] - {obj}
            for target in sorted(neighbors):
                related[target] += 1 / len(neighbors)
        related.pop(obj, None)
        groups.append({'object': obj, 'functions': pending,
                       'bytes': sum(functions[key]['bytes'] for key in pending),
                       'untriaged': sum(functions[key]['status'] == 'untriaged' for key in pending),
                       'related_objects': dict(related.most_common())})
    groups.sort(key=lambda group: (-group['bytes'], group['object']))
    output = {'commit': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
              'baseline': str(baseline_path.resolve()), 'baseline_sha256': digest(baseline_path), 'sources': baseline['sources'],
              'hashes': baseline['hashes'], 'objects': objects, 'functions': functions, 'groups': groups}
    save(args.output, output)
    print(f'{len(groups)} object groups, {sum(len(group["functions"]) for group in groups)} remaining functions, '
          f'{sum(group["bytes"] for group in groups)} remaining bytes')
    print(args.output)


def record(args):
    if len(args.function.split('/')) != 3:
        raise SystemExit('Use a library/object/function key')
    if not args.evidence.strip():
        raise SystemExit('Record authorization or source evidence')
    with locked_state(args.state) as state:
        row = state['functions'].setdefault(args.function, {})
        if args.additional_trials is not None:
            if args.blocker is not None:
                raise SystemExit('Record blockers separately from additional trial authorization')
            if row.get('attempts') is not None:
                raise SystemExit('Additional trials require an unknown previous attempt count')
            additional = row.get('additional_trials')
            if additional:
                if additional['limit'] != args.additional_trials or additional['evidence'] != args.evidence:
                    raise SystemExit('Additional trial authorization already exists; its budget cannot be replaced')
            else:
                row['additional_trials'] = {'attempts': 0, 'limit': args.additional_trials,
                                            'evidence': args.evidence, 'history_start': len(row.get('history', []))}
        else:
            if args.attempts is not None:
                if row.get('additional_trials'):
                    raise SystemExit('Reconcile the additional trial history before recording a previous total')
                if args.attempts < (row.get('attempts') or 0):
                    raise SystemExit('Attempt counts cannot decrease')
                row['attempts'] = args.attempts
            row.update(blocker=args.blocker, evidence=args.evidence)
        save(args.state, state)


def compile_candidate(source, library, output, tree):
    extra = os.environ.get('MATCH_EXTRA_CFLAGS', '').split()
    run = subprocess.run([match.tool(library, 'gcc'), *match.cflags(library), *extra, '-c', str(source),
                          '-o', str(output)], cwd=tree, capture_output=True, text=True)
    output.with_suffix('.log').write_text(run.stdout + run.stderr)
    if run.returncode:
        return False
    postprocess = match.TARGETS['postprocess'] + match.TARGETS['libraries'][library].get('postprocess', [])
    subprocess.run([match.tool(library, 'objcopy'), *postprocess, str(output)], check=True)
    return True


def validate_sources():
    directory = ROOT / 'build' / 'batch'
    directory.mkdir(parents=True, exist_ok=True)
    tree = pathlib.Path(tempfile.mkdtemp(prefix='baseline-', dir=directory))
    for name in ('include', 'config', 'src'):
        shutil.copytree(ROOT / name, tree / name)
    shutil.copy2(ROOT / 'targets.json', tree / 'targets.json')
    hashes = {str(path.relative_to(tree)): digest(path) for path in tree.rglob('*') if path.is_file()}
    for name in ('vendor', 'toolchain'):
        (tree / name).symlink_to(ROOT / name, target_is_directory=True)
    records, failures = {}, {}
    sources = sorted((tree / 'src').glob('*/*.c'))
    for source in sources:
        library = source.parent.name
        key = f'{library}/{source.stem}'
        output = tree / 'objects' / library / f'{source.stem}.o'
        output.parent.mkdir(parents=True, exist_ok=True)
        if not compile_candidate(source, library, output, tree):
            failures[key] = {'error': 'compilation', 'log': str(output.with_suffix('.log'))}
            continue
        vendor = ROOT / 'build' / 'orig' / library / output.name
        theirs, ours = match.functions(vendor), match.functions(output)
        matching = sorted(name for name, value in ours.items() if value == theirs.get(name))
        differing = sorted(set(ours) - set(matching))
        records[key] = {'matching': matching, 'differing': differing,
                        'bytes': sum(len(theirs[name]['bytes']) for name in matching),
                        'whole': set(theirs) <= set(ours) and not match.compare_objects(vendor, output)}
        if differing:
            failures[key] = records[key]
    report = tree / 'result.json'
    save(report, {'sources': [str(source.relative_to(tree)) for source in sources], 'hashes': hashes,
                  'results': {'after': records}, 'failures': failures})
    if failures:
        raise SystemExit(f'Accepted sources differ; see {report}')
    print(report)
    return report


def data_differences(vendor, candidate):
    expected, expected_relocations, _ = match.object_layout(vendor)
    actual, actual_relocations, _ = match.object_layout(candidate)
    problems = []
    for section in actual:
        name, _, flags, _, _, size, _ = section
        if not size or flags & 0x30 or not name.startswith(('.rodata', '.data', '.bss')):
            continue
        candidates = [value for value in expected if match.unnumbered(value[0]) == match.unnumbered(name)]
        if not any(section[1:] == value[1:] and actual_relocations.get(name, []) ==
                   expected_relocations.get(value[0], []) for value in candidates):
            problems.append(name)
    return problems


def check(args):
    index = json.loads(args.inventory.read_text())
    verify_inputs(index)
    manifest = json.loads(args.manifest.read_text())
    directory = ROOT / 'build' / 'batch'
    directory.mkdir(parents=True, exist_ok=True)
    run = pathlib.Path(tempfile.mkdtemp(prefix='check-', dir=directory))
    for name in ('include', 'config'):
        shutil.copytree(ROOT / name, run / name)
    for name in ('vendor', 'toolchain'):
        (run / name).symlink_to(ROOT / name, target_is_directory=True)
    shutil.copy2(ROOT / 'targets.json', run / 'targets.json')
    shutil.copy2(args.manifest, run / 'manifest.json')
    results = []
    with locked_state(args.state) as state:
        for number, entry in enumerate(manifest['objects']):
            obj = entry['object']
            if obj not in index['objects']:
                raise SystemExit(f'Unknown object {obj}')
            library, name = obj.split('/')
            vendor = ROOT / 'build' / 'orig' / library / f'{name}.o'
            if digest(vendor) != index['objects'][obj]['vendor_sha256']:
                raise SystemExit(f'{obj}: vendor input changed')
            source = pathlib.Path(entry['source'])
            if not source.is_absolute():
                source = args.manifest.resolve().parent / source
            source_digest = digest(source)
            context = {name: value for name, value in index['hashes'].items()
                       if name.startswith(('include/', 'config/')) or name == 'targets.json'}
            fingerprint = hashlib.sha256((source_digest + json.dumps(context, sort_keys=True)).encode()).hexdigest()
            keys = [f'{obj}/{name}' for name in entry['functions']]
            if not keys or any(key not in index['functions'] for key in keys):
                raise SystemExit(f'{obj}: list the vendor functions being attempted')
            for key in keys:
                row = state['functions'].get(key, {})
                if row.get('blocker'):
                    raise SystemExit(f'{key}: parked; record new evidence before retrying')
                attempts = row.get('attempts')
                additional = row.get('additional_trials')
                if attempts is None and not additional:
                    raise SystemExit(f'{key}: record its previous attempt count or authorize additional trials first')
                replay = any(item['sha256'] == fingerprint for item in row.get('history', []))
                if not replay:
                    if attempts is not None and attempts >= 3:
                        raise SystemExit(f'{key}: three-candidate limit reached')
                    if attempts is None and additional['attempts'] >= additional['limit']:
                        raise SystemExit(f'{key}: additional trial limit reached')
            candidate = run / f'{number:03d}' / library / f'{name}.c'
            candidate.parent.mkdir(parents=True)
            shutil.copy2(source, candidate)
            charged = []
            for key in keys:
                row = state['functions'][key]
                if not any(item['sha256'] == fingerprint for item in row.get('history', [])):
                    if row.get('attempts') is None:
                        row['additional_trials']['attempts'] += 1
                    else:
                        row['attempts'] += 1
                    row.setdefault('history', []).append({'sha256': fingerprint, 'run': str(candidate),
                                                          'status': 'started'})
                    charged.append(key)
            save(args.state, state)
            output = candidate.with_suffix('.o')
            record = {'object': obj, 'source_sha256': source_digest,
                      'candidate_sha256': fingerprint, 'requested': entry['functions']}
            if not compile_candidate(candidate, library, output, run):
                record.update(acceptable=False, error='compilation', log=str(output.with_suffix('.log')))
            else:
                theirs, ours = match.functions(vendor), match.functions(output)
                differences = {name: [part for part in ('bytes', 'section', 'relocations')
                                      if value[part] != theirs.get(name, {}).get(part)]
                               for name, value in ours.items() if value != theirs.get(name)}
                previous = {key.rsplit('/', 1)[1] for key, row in index['functions'].items()
                            if key.rsplit('/', 1)[0] == obj and row['matched']}
                lost = sorted(name for name in previous if ours.get(name) != theirs[name])
                undeclared = sorted(set(ours) - previous - set(entry['functions']))
                missing = sorted(set(entry['functions']) - set(ours))
                data = data_differences(vendor, output)
                whole = match.compare_objects(vendor, output) if index['objects'][obj]['whole'] else []
                record.update(differences=differences, lost=lost, undeclared=undeclared,
                              missing=missing, data_differences=data, whole_differences=whole,
                              acceptable=not any((differences, lost, undeclared, missing, data, whole)))
            results.append(record)
            for key in charged:
                history = next(item for item in state['functions'][key]['history']
                               if item['sha256'] == fingerprint)
                history['status'] = 'matching' if record['acceptable'] else 'differing'
            save(args.state, state)
            save(run / 'result.json', {'inventory_sha256': digest(args.inventory), 'results': results})
            print(f'{obj}: ' + ('MATCH' if record['acceptable'] else 'DIFFER'))
    print(run / 'result.json')
    return int(any(not result['acceptable'] for result in results))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    plan = commands.add_parser('inventory')
    plan.add_argument('--baseline', type=pathlib.Path)
    plan.add_argument('--state', required=True, type=pathlib.Path)
    plan.add_argument('--output', type=pathlib.Path, default=ROOT / 'build' / 'batch' / 'inventory.json')
    triage = commands.add_parser('record', description='Record history or evidence. With no count option, update '
                                'only blocker and evidence. Additional trial authorization preserves existing blockers.')
    triage.add_argument('function')
    triage.add_argument('--state', required=True, type=pathlib.Path)
    counts = triage.add_mutually_exclusive_group()
    counts.add_argument('--attempts', type=int, choices=range(4),
                        help='known previous total; the default cap remains three candidates')
    counts.add_argument('--additional-trials', type=int, choices=range(1, 16),
                        help='explicit authorization for up to 15 additional candidates only when the previous '
                             'total is unknown; evidence must identify approval; this preserves history, leaves '
                             'the previous total unknown, and cannot reset or replace an existing budget')
    triage.add_argument('--blocker')
    triage.add_argument('--evidence', required=True)
    trial = commands.add_parser('check')
    trial.add_argument('--inventory', required=True, type=pathlib.Path)
    trial.add_argument('--manifest', required=True, type=pathlib.Path)
    trial.add_argument('--state', required=True, type=pathlib.Path)
    args = parser.parse_args()
    return {'inventory': inventory, 'record': record, 'check': check}[args.command](args)


if __name__ == '__main__':
    raise SystemExit(main())
