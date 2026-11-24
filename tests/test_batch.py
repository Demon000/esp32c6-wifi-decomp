import csv
import hashlib
import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
COMMAND = [sys.executable, str(ROOT / 'tools' / 'batch.py')]
KEY = 'libcoexist/coexist_dbg/coex_gpio_debug_max_event_get'


class BatchTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory()
        cls.directory = pathlib.Path(cls.temporary.name)
        sources = sorted(str(path.relative_to(ROOT)) for path in (ROOT / 'src').glob('*/*.c'))
        paths = [ROOT / source for source in sources] + [ROOT / 'targets.json']
        paths += [path for name in ('include', 'config') for path in (ROOT / name).rglob('*') if path.is_file()]
        records = {source.removeprefix('src/').removesuffix('.c'): {'matching': [], 'whole': False}
                   for source in sources}
        with (ROOT / 'docs' / 'functions.csv').open(newline='') as handle:
            for row in csv.DictReader(handle):
                if row['matched'] == 'True':
                    records[f'{row["library"]}/{row["object"]}']['matching'].append(row['function'])
        records['libcoexist/coexist_dbg']['whole'] = True
        baseline = {'sources': sources, 'hashes': {str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest()
                                                  for path in paths},
                    'failures': {}, 'results': {'after': records}}
        path = cls.directory / 'baseline.json'
        path.write_text(json.dumps(baseline))
        cls.inventory = cls.directory / 'inventory.json'
        subprocess.run([*COMMAND, 'inventory', '--baseline', str(path), '--state', str(cls.directory / 'empty.json'),
                        '--output', str(cls.inventory)], cwd=ROOT, check=True, capture_output=True, text=True)

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def prepare(self, name, attempts):
        directory = self.directory / name
        directory.mkdir()
        state = directory / 'state.json'
        if attempts is not None:
            subprocess.run([*COMMAND, 'record', KEY, '--state', str(state), '--attempts', str(attempts),
                            '--evidence', 'Candidate accounting fixture'], cwd=ROOT, check=True)
        source = directory / 'coexist_dbg.c'
        source.write_text((ROOT / 'src/libcoexist/coexist_dbg.c').read_text())
        manifest = directory / 'manifest.json'
        manifest.write_text(json.dumps({'objects': [{'object': 'libcoexist/coexist_dbg',
                                                     'source': str(source),
                                                     'functions': [KEY.rsplit('/', 1)[1]]}]}))
        return state, source, manifest

    def run_check(self, state, manifest):
        return subprocess.run([*COMMAND, 'check', '--inventory', str(self.inventory), '--state', str(state),
                               '--manifest', str(manifest)], cwd=ROOT, capture_output=True, text=True)

    def run_record(self, state, *options, evidence='User approved additional trials for undocumented history'):
        return subprocess.run([*COMMAND, 'record', KEY, '--state', str(state), '--evidence', evidence, *options],
                              cwd=ROOT, capture_output=True, text=True)

    def test_matching_replay_does_not_consume_another_candidate(self):
        state, source, manifest = self.prepare('replay', 2)
        for _ in range(2):
            result = self.run_check(state, manifest)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            report = json.loads(pathlib.Path(result.stdout.splitlines()[-1]).read_text())
            self.assertTrue(report['results'][0]['acceptable'])
            self.assertEqual(json.loads(state.read_text())['functions'][KEY]['attempts'], 3)
        source.write_text(source.read_text().replace('COEX_GPIO_DEBUG_MAX_EVENT 5', 'COEX_GPIO_DEBUG_MAX_EVENT 6'))
        result = self.run_check(state, manifest)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('three-candidate limit', result.stderr)
        self.assertEqual(json.loads(state.read_text())['functions'][KEY]['attempts'], 3)

    def test_differing_candidate_reports_regression_without_editing_accepted_source(self):
        state, source, manifest = self.prepare('regression', 0)
        accepted = ROOT / 'src/libcoexist/coexist_dbg.c'
        before = accepted.read_bytes()
        source.write_text(source.read_text().replace('COEX_GPIO_DEBUG_MAX_EVENT 5', 'COEX_GPIO_DEBUG_MAX_EVENT 6'))
        result = self.run_check(state, manifest)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        report = json.loads(pathlib.Path(result.stdout.splitlines()[-1]).read_text())['results'][0]
        function = KEY.rsplit('/', 1)[1]
        self.assertIn('bytes', report['differences'][function])
        self.assertIn(function, report['lost'])
        self.assertTrue(report['whole_differences'])
        self.assertFalse(report['acceptable'])
        self.assertEqual(accepted.read_bytes(), before)

    def test_unknown_history_requires_explicit_authorization(self):
        for name, row in (('absent', {}), ('null', {'attempts': None})):
            with self.subTest(name=name):
                state, source, manifest = self.prepare(name, None)
                state.write_text(json.dumps({'functions': {KEY: row}}))
                before = state.read_bytes()
                result = self.run_check(state, manifest)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('authorize additional trials', result.stderr)
                self.assertEqual(state.read_bytes(), before)

    def test_authorized_budget_preserves_history_and_deduplicates_replays(self):
        state, source, manifest = self.prepare('additional', 0)
        result = self.run_check(state, manifest)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        legacy = json.loads(state.read_text())
        del legacy['functions'][KEY]['attempts']
        history = legacy['functions'][KEY]['history']
        state.write_text(json.dumps(legacy))
        result = self.run_record(state, '--additional-trials', '2')
        self.assertEqual(result.returncode, 0, result.stderr)
        authorized = json.loads(state.read_text())['functions'][KEY]
        self.assertNotIn('attempts', authorized)
        self.assertEqual(authorized['history'], history)
        self.assertEqual(authorized['evidence'], legacy['functions'][KEY]['evidence'])
        self.assertEqual(authorized['additional_trials'], {
            'attempts': 0, 'limit': 2, 'history_start': len(history),
            'evidence': 'User approved additional trials for undocumented history'})
        before = state.read_bytes()
        result = self.run_check(state, manifest)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(state.read_bytes(), before)
        original = source.read_text()
        for value in (6, 7):
            source.write_text(original.replace('COEX_GPIO_DEBUG_MAX_EVENT 5', f'COEX_GPIO_DEBUG_MAX_EVENT {value}'))
            result = self.run_check(state, manifest)
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            report = json.loads(pathlib.Path(result.stdout.splitlines()[-1]).read_text())['results'][0]
            self.assertIn(KEY.rsplit('/', 1)[1], report['differences'])
        exhausted = json.loads(state.read_text())['functions'][KEY]
        self.assertNotIn('attempts', exhausted)
        self.assertEqual(exhausted['history'][:len(history)], history)
        self.assertEqual(exhausted['additional_trials']['attempts'], 2)
        self.assertEqual(len(exhausted['history']), len(history) + 2)
        before = state.read_bytes()
        source.write_text(original.replace('COEX_GPIO_DEBUG_MAX_EVENT 5', 'COEX_GPIO_DEBUG_MAX_EVENT 6'))
        result = self.run_check(state, manifest)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertTrue(pathlib.Path(result.stdout.splitlines()[-1]).is_file())
        self.assertEqual(state.read_bytes(), before)
        result = self.run_record(state, '--additional-trials', '2')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(state.read_bytes(), before)
        source.write_text(original.replace('COEX_GPIO_DEBUG_MAX_EVENT 5', 'COEX_GPIO_DEBUG_MAX_EVENT 8'))
        result = self.run_check(state, manifest)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('additional trial limit', result.stderr)
        self.assertEqual(state.read_bytes(), before)
        for options in (('--additional-trials', '15'), ('--attempts', '0')):
            result = self.run_record(state, *options)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(state.read_bytes(), before)

    def test_failed_compilation_consumes_authorized_trial_with_unknown_total(self):
        state, source, manifest = self.prepare('failure', None)
        state.write_text(json.dumps({'functions': {KEY: {'attempts': None}}}))
        result = self.run_record(state, '--additional-trials', '1')
        self.assertEqual(result.returncode, 0, result.stderr)
        original = source.read_text()
        source.write_text('#error incomplete candidate\n' + original)
        for _ in range(2):
            result = self.run_check(state, manifest)
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            report = json.loads(pathlib.Path(result.stdout.splitlines()[-1]).read_text())['results'][0]
            self.assertEqual(report['error'], 'compilation')
            row = json.loads(state.read_text())['functions'][KEY]
            self.assertIsNone(row['attempts'])
            self.assertEqual(row['additional_trials']['attempts'], 1)
            self.assertEqual(len(row['history']), 1)
        before = state.read_bytes()
        source.write_text(original)
        result = self.run_check(state, manifest)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('additional trial limit', result.stderr)
        self.assertEqual(state.read_bytes(), before)

    def test_authorization_limits_and_known_history_remain_separate(self):
        state, source, manifest = self.prepare('limits', None)
        for value in ('0', '16'):
            result = self.run_record(state, '--additional-trials', value)
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse(state.exists())
        result = self.run_record(state, '--additional-trials', '15', evidence=' ')
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(state.exists())
        result = self.run_record(state, '--additional-trials', '15', '--attempts', '0')
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(state.exists())
        result = self.run_record(state, '--additional-trials', '15')
        self.assertEqual(result.returncode, 0, result.stderr)
        row = json.loads(state.read_text())['functions'][KEY]
        self.assertNotIn('attempts', row)
        self.assertEqual(row['additional_trials']['limit'], 15)
        before = state.read_bytes()
        result = self.run_record(state, '--additional-trials', '15', evidence='Different authorization')
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(state.read_bytes(), before)
        for attempts in (0, 3):
            with self.subTest(attempts=attempts):
                state, source, manifest = self.prepare(f'known-{attempts}', attempts)
                before = state.read_bytes()
                result = self.run_record(state, '--additional-trials', '15')
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('unknown previous attempt count', result.stderr)
                self.assertEqual(state.read_bytes(), before)
                if attempts == 3:
                    result = self.run_check(state, manifest)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn('three-candidate limit', result.stderr)
                    self.assertEqual(state.read_bytes(), before)

    def test_authorization_keeps_unknown_parked_function_blocked_until_new_evidence(self):
        state, source, manifest = self.prepare('parked', None)
        result = self.run_record(state, '--blocker', 'Pending source type', evidence='Historical rejection')
        self.assertEqual(result.returncode, 0, result.stderr)
        parked = json.loads(state.read_text())['functions'][KEY]
        self.assertNotIn('attempts', parked)
        result = self.run_record(state, '--additional-trials', '1', '--blocker', 'Another blocker')
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(json.loads(state.read_text())['functions'][KEY], parked)
        result = self.run_record(state, '--additional-trials', '1')
        self.assertEqual(result.returncode, 0, result.stderr)
        row = json.loads(state.read_text())['functions'][KEY]
        self.assertEqual(row['blocker'], parked['blocker'])
        self.assertEqual(row['evidence'], parked['evidence'])
        before = state.read_bytes()
        result = self.run_check(state, manifest)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('parked', result.stderr)
        self.assertEqual(state.read_bytes(), before)
        result = self.run_record(state, evidence='Vendor type evidence resolves the recorded blocker')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(state.read_text())['functions'][KEY]['additional_trials'], row['additional_trials'])
        result = self.run_check(state, manifest)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn('attempts', json.loads(state.read_text())['functions'][KEY])


if __name__ == '__main__':
    unittest.main()
