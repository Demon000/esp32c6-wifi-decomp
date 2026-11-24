import json
import os
import pathlib
import subprocess
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
GHIDRA = pathlib.Path(os.environ.get('GHIDRA_HOME', '/opt/ghidra'))


@unittest.skipUnless((GHIDRA / 'support/analyzeHeadless').is_file(), 'Ghidra is not installed')
class DraftTests(unittest.TestCase):
    def test_imported_headers_preserve_layouts_and_apply_global_types(self):
        result = subprocess.run([sys.executable, 'tools/draft.py', 'libphy/phy_init',
                                 '--types', 'libphy=include/phy_api.h'], cwd=ROOT,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        directory = pathlib.Path(result.stdout.splitlines()[-1])
        report = json.loads((directory / 'libphy/phy_init.json').read_text())
        self.assertEqual(report['type_sizes']['phy_params'], 424)
        self.assertEqual(report['type_sizes']['phy_cal_data'], 440)
        self.assertIn('phy_param', report['applied_types'])
        self.assertIn('g_phyFuns', report['applied_types'])
        functions = {row['function']: row for row in report['functions']}
        self.assertTrue(functions['reg_set_new']['completed'])
        self.assertTrue(functions['phy_rfcal_data_sub']['completed'])
        self.assertTrue((directory / 'libphy/phy_init.c').is_file())


if __name__ == '__main__':
    unittest.main()
