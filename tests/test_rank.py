import pathlib
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'tools'))
import match
import rank


class RankingTests(unittest.TestCase):
    def test_function_ranges_include_local_labels_and_separate_shared_sections(self):
        with tempfile.TemporaryDirectory() as directory:
            source = pathlib.Path(directory) / 'ranges.S'
            output = source.with_suffix('.o')
            source.write_text('''\
.text
.global first
.type first, @function
first:
    addi sp, sp, -16
    li a0, 2
.Lloop:
    addi a0, a0, -1
    bnez a0, .Lloop
    addi sp, sp, 16
    ret
.size first, .-first
.global second
.type second, @function
second:
    li a0, 42
    ret
.size second, .-second
.section .text.third, "ax", @progbits
.global third
.type third, @function
third:
    li a0, 3
    ret
.size third, .-third
''')
            subprocess.run([match.tool('libpp', 'as'), '-march=rv32imc', '-mabi=ilp32',
                            '-o', str(output), str(source)], check=True)
            rows = rank.analyse('libpp', output)
            self.assertEqual(rows['first']['instructions'], 6)
            self.assertEqual(rows['first']['branches'], 1)
            self.assertEqual(rows['first']['loops'], 1)
            self.assertEqual(rows['first']['frame'], 16)
            self.assertEqual(rows['second']['instructions'], 2)
            self.assertEqual(rows['second']['branches'], 0)
            self.assertEqual(rows['third']['instructions'], 2)


if __name__ == '__main__':
    unittest.main()
