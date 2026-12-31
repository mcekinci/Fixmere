"""The release check for /dependentloadflag:0x800 reads the right field in x64 and x86 programs."""
import importlib.util
import os
from pathlib import Path
import struct
import sys
import unittest

TOOLS = Path(__file__).resolve().parents[1] / 'tools'
sys.path.insert(0, str(TOOLS))
from pe_binary import PE

spec = importlib.util.spec_from_file_location('check_load_flags', TOOLS / 'release/check-load-flags.py')
check = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check)


class LoadFlags(unittest.TestCase):
    def test_flag_is_required(self):
        for folder, field in (('System32', 78), ('SysWOW64', 54)):
            path = Path(os.environ['SystemRoot']) / folder / 'cmd.exe'
            data = bytearray(path.read_bytes())
            original = PE(path, data)
            self.assertEqual(original.is64, field == 78)
            for value, accepted in ((0x800, True), (0, False), (0x1000, False)):
                struct.pack_into('<H', data, original.offset(original.dirs[10][0]) + field, value)
                self.assertEqual(check.problem(PE(path, data)) is None, accepted, (folder, hex(value)))
            pe = PE(path, data)
            pe.dirs[10] = (0, 0)  # no load configuration, and more imports than KERNEL32
            self.assertIn('no load configuration', check.problem(pe))


if __name__ == '__main__':
    unittest.main()
