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


if __name__ == '__main__':
    unittest.main()
