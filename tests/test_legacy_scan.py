"""The public scan lets a short label through inside an x64 RIP-relative load only when the load reads data."""
import importlib.util
import struct
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('legacy_scan', HERE / 'tools' / 'release' / 'legacy-scan.py')
scan = importlib.util.module_from_spec(spec)
spec.loader.exec_module(scan)


class FakeImage:
    """Only what the tested Image methods read: raw bytes, sections and data directories."""
    def __init__(self, raw, sections):
        self.raw, self.sections, self.dirs = raw, sections, [(0, 0)] * 16
    directory_overlap = scan.Image.directory_overlap
    word, map, data = scan.Image.word, scan.Image.map, scan.Image.data


class RipRelativeLoad(unittest.TestCase):
    def image(self, target):
        text = scan.Section('.text', 0x1000, 0x400, 0x600, 0x200, 0x60000020)
        data = scan.Section('.data', 0x2000, 0x600, 0x800, 0x200, 0xc0000040)  # zero-filled tail up to 0x3000
        reloc = scan.Section('.reloc', 0x3000, 0x800, 0xa00, 0x200, 0x42000040)
        raw = bytearray(0xa00)
        pos = 0x410  # the two label bytes open the displacement of mov rcx, [rip+disp32] at RVA 0x100d
        raw[pos - 3:pos] = b'\x48\x8b\x0d'
        struct.pack_into('<i', raw, pos, target - (0x1010 + 4))
        return FakeImage(bytes(raw), [text, data, reloc]), pos, 0x1010

    def test_load_from_data_tail_is_a_field(self):
        image, pos, addr = self.image(0x2f00)
        self.assertEqual(scan.Image.instruction(image, pos, addr, 0x1000, 0x1100), 'RIP-relative load')

    def test_load_from_code_or_past_the_section_is_refused(self):
        for target in (0x1080, 0x2ffc, 0x5000):
            image, pos, addr = self.image(target)
            with self.assertRaises(ValueError):
                scan.Image.instruction(image, pos, addr, 0x1000, 0x1100)

    def test_outside_the_function_is_not_a_field(self):
        image, pos, addr = self.image(0x2f00)
        self.assertIsNone(scan.Image.instruction(image, pos, addr, 0x1010, 0x1100))


class VolatileMetadata(unittest.TestCase):
    """A short label inside an RVA of the linker's volatile access table is a field, nothing else is."""
    def image(self, version=0x80038003, entries=(0x1010, 0x1020, 0x1030)):
        text = scan.Section('.text', 0x1000, 0x400, 0x600, 0x200, 0x60000020)
        rdata = scan.Section('.rdata', 0x2000, 0x600, 0x800, 0x200, 0x40000040)
        raw = bytearray(0x800)
        config = 0x600  # load config at RVA 0x2000, 0x140 bytes
        struct.pack_into('<I', raw, config, 0x140)
        struct.pack_into('<Q', raw, config + 0x100, 0x140000000 + 0x2180)
        struct.pack_into('<6I', raw, 0x780, 24, version, 0x21a0, 4*len(entries), 0, 0)
        for i, value in enumerate(entries):
            struct.pack_into('<I', raw, 0x7a0 + 4*i, value)
        image = FakeImage(bytes(raw), [text, rdata])
        image.wide, image.base = True, 0x140000000
        image.dirs[10] = (0x2000, 0x140)
        return image

    def test_access_table_entry_is_a_field(self):
        self.assertTrue(scan.Image.volatile_entry(self.image(), 0x21a4))

    def test_unknown_version_unsorted_or_non_code_entries_are_refused(self):
        self.assertFalse(scan.Image.volatile_entry(self.image(version=0x80038004), 0x21a4))
        self.assertFalse(scan.Image.volatile_entry(self.image(entries=(0x1020, 0x1010, 0x1030)), 0x21a4))
        self.assertFalse(scan.Image.volatile_entry(self.image(entries=(0x1010, 0x2010, 0x2020)), 0x21a4))
        with self.assertRaises(ValueError):
            scan.Image.volatile_entry(self.image(entries=(0x1010, 0x1020, 0x9000)), 0x21a4)

    def test_outside_the_table_is_not_a_field(self):
        self.assertFalse(scan.Image.volatile_entry(self.image(), 0x21ac))
        self.assertFalse(scan.Image.volatile_entry(self.image(), 0x21a6))


if __name__ == '__main__':
    unittest.main(argv=sys.argv[:1])
