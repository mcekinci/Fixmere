"""The public scan lets a short label through only inside a machine-code or metadata field it can prove."""
import importlib.util
import runpy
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
    one_relocation, relocations = scan.Image.one_relocation, scan.Image.relocations


class RipRelativeLoad(unittest.TestCase):
    def image(self, target, code=b'\x48\x8b\x0d'):
        text = scan.Section('.text', 0x1000, 0x400, 0x600, 0x200, 0x60000020)
        data = scan.Section('.data', 0x2000, 0x600, 0x800, 0x200, 0xc0000040)  # zero-filled tail up to 0x3000
        reloc = scan.Section('.reloc', 0x3000, 0x800, 0xa00, 0x200, 0x42000040)
        raw = bytearray(0xa00)
        pos = 0x410  # the two label bytes open the displacement of mov rcx, [rip+disp32] at RVA 0x100d
        raw[pos - 3:pos] = code
        struct.pack_into('<i', raw, pos, target - (0x1010 + 4))
        return FakeImage(bytes(raw), [text, data, reloc]), pos, 0x1010

    def test_address_of_data_is_a_field_and_of_code_is_not(self):
        lea = b'\x4c\x8d\x0d'  # lea r9, [rip+disp32]
        image, pos, addr = self.image(0x2ffc, lea)
        self.assertEqual(scan.Image.instruction(image, pos, addr, 0x1000, 0x1100), 'RIP-relative address')
        for target in (0x1080, 0x5000):
            image, pos, addr = self.image(target, lea)
            with self.assertRaises(ValueError):
                scan.Image.instruction(image, pos, addr, 0x1000, 0x1100)
        image, pos, addr = self.image(0x2ffc, b'\x4c\x8d\x4d')  # lea r9, [rbp+disp8]: not this form
        self.assertIsNone(scan.Image.instruction(image, pos, addr, 0x1000, 0x1100))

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


class HandlerStub(unittest.TestCase):
    """A short label inside the FuncInfo address of an x86 C++ exception stub is a field, nothing else is."""
    def check(self, move=0xb8, jump=0xe9, magic=0x19930522, relocated=0x1011, to=0x1100, label=0x411, length=2):
        text = scan.Section('.text', 0x1000, 0x400, 0x600, 0x200, 0x60000020)
        rdata = scan.Section('.rdata', 0x2000, 0x600, 0x800, 0x200, 0x40000040)
        reloc = scan.Section('.reloc', 0x3000, 0x800, 0xa00, 0x200, 0x42000040)
        raw = bytearray(0xa00)
        raw[0x410], raw[0x415] = move, jump
        struct.pack_into('<I', raw, 0x411, 0x400000 + 0x2040)
        struct.pack_into('<i', raw, 0x416, to - 0x101a)
        struct.pack_into('<I', raw, 0x640, magic)
        struct.pack_into('<IIHH', raw, 0x800, 0x1000, 12, 0x3000 | relocated - 0x1000, 0)
        image = FakeImage(bytes(raw), [text, rdata, reloc])
        image.base, image.dirs[5] = 0x400000, (0x3000, 12)
        return scan.Image.handler_stub(image, 0x1000 + label - 0x400, label, label + length)

    def test_every_place_inside_the_address_is_a_field(self):
        for label in (0x411, 0x412, 0x413):
            self.assertTrue(self.check(label=label))

    def test_anything_else_is_refused(self):
        for change in ({'move': 0xb9}, {'jump': 0xe8}, {'magic': 0x19930523}, {'relocated': 0x1012}, {'to': 0x2040},
                       {'to': 0x9000}, {'label': 0x410}, {'label': 0x414}, {'label': 0x416}):
            self.assertFalse(self.check(**change), change)


class ConstantAddress(unittest.TestCase):
    """A short label inside the relocated address of a read-only constant (x86) is a field."""
    def check(self, target=0x2040, relocated=0x1013, label=0x414, length=2, holder=0x60000020):
        text = scan.Section('.text', 0x1000, 0x400, 0x600, 0x200, holder)
        rdata = scan.Section('.rdata', 0x2000, 0x600, 0x800, 0x200, 0x40000040)
        reloc = scan.Section('.reloc', 0x3000, 0x800, 0xa00, 0x200, 0x42000040)
        raw = bytearray(0xa00)
        struct.pack_into('<I', raw, 0x413, 0x400000 + target)
        struct.pack_into('<IIHH', raw, 0x800, 0x1000, 12, 0x3000 | relocated - 0x1000, 0)
        image = FakeImage(bytes(raw), [text, rdata, reloc])
        image.base, image.dirs[5] = 0x400000, (0x3000, 12)
        return scan.Image.constant_address(image, 0x1000 + label - 0x400, label, label + length)

    def test_every_place_inside_the_address_is_a_field(self):
        for label in (0x413, 0x414, 0x415):
            self.assertTrue(self.check(label=label))
            self.assertTrue(self.check(label=label, holder=0x40000040))

    def test_anything_else_is_refused(self):
        for change in ({'holder': 0xc0000040}, {'target': 0x9000}, {'target': 0x3400}, {'target': 0x3004}, {'relocated': 0x1012}, {'relocated': 0x1014},
                       {'label': 0x412}, {'label': 0x416}, {'length': 4}):
            self.assertFalse(self.check(**change), change)


class HandlerPush(unittest.TestCase):
    """A short label inside the handler address at the start of an x86 function with C++ exceptions is a field."""
    def check(self, push=b'\x6a\xff\x68', load=b'\x64\xa1\0\0\0\0', target=0x1100, relocated=0x1013, label=0x414, length=2):
        text = scan.Section('.text', 0x1000, 0x400, 0x600, 0x200, 0x60000020)
        rdata = scan.Section('.rdata', 0x2000, 0x600, 0x800, 0x200, 0x40000040)
        reloc = scan.Section('.reloc', 0x3000, 0x800, 0xa00, 0x200, 0x42000040)
        raw = bytearray(0xa00)
        raw[0x413-len(push):0x413], raw[0x417:0x417+len(load)] = push, load
        struct.pack_into('<I', raw, 0x413, 0x400000 + target)
        struct.pack_into('<IIHH', raw, 0x800, 0x1000, 12, 0x3000 | relocated - 0x1000, 0)
        image = FakeImage(bytes(raw), [text, rdata, reloc])
        image.base, image.dirs[5] = 0x400000, (0x3000, 12)
        return scan.Image.handler_push(image, 0x1000 + label - 0x400, label, label + length)

    def test_every_place_inside_the_address_is_a_field(self):
        for label in (0x413, 0x414, 0x415):
            self.assertTrue(self.check(label=label))

    def test_anything_else_is_refused(self):
        for change in ({'push': b'\x6a\xfe\x68'}, {'load': b'\x64\xa1\0\0\0\1'}, {'target': 0x2040}, {'target': 0x9000},
                       {'relocated': 0x1014}, {'label': 0x412}, {'label': 0x416}, {'length': 4}):
            self.assertFalse(self.check(**change), change)

    # The compiler's other order: mov eax, fs:[0]; push -1; push offset handler stub; push eax; mov fs:[0], esp.
    def test_the_other_order_is_a_field(self):
        other = {'push': b'\x64\xa1\0\0\0\0\x6a\xff\x68', 'load': b'\x50\x64\x89\x25\0\0\0\0'}
        for label in (0x413, 0x414, 0x415):
            self.assertTrue(self.check(**other, label=label))
        for change in ({'push': b'\x64\xa1\0\0\0\1\x6a\xff\x68'}, {'load': b'\x51\x64\x89\x25\0\0\0\0'}, {'load': b'\x50\x64\x89\x25\0\0\0\1'},
                       {'push': b'\x6a\xff\x68'}, {'target': 0x2040}, {'relocated': 0x1014}, {'label': 0x412}, {'label': 0x416}):
            self.assertFalse(self.check(**{**other, **change}), change)


class RichChecksum(unittest.TestCase):
    """The last checksum byte before the linker's word Rich is a field, in 32-bit and 64-bit programs, only when the checksum is right."""
    def check(self, wide, damage=None):
        rol = lambda n, bits: ((n << bits % 32) | (n >> (32 - bits % 32))) & 0xffffffff
        for tool in range(0x01000000, 0x80000000, 0x10001):  # until the key ends in the letter M, as in the real program
            raw = bytearray(0x100)
            raw[:2] = b'MZ'
            raw[60:64] = struct.pack('<I', 0xf8)
            key = 0x80 + sum(rol(raw[i], i) for i in range(0x80) if not 60 <= i < 64) + rol(tool, 1) & 0xffffffff
            words = [0x536e6144, 0, 0, 0, tool, 1]
            if (words[-1] ^ key) >> 24 == 0x4d:
                break
        else:
            self.fail('no key')
        struct.pack_into('<6I', raw, 0x80, *(word ^ key for word in words))
        raw[0x98:0xa0] = b'Rich' + struct.pack('<I', key)
        if damage is not None:
            raw[damage] ^= 1
        image = FakeImage(bytes(raw), [])
        image.pe, image.wide = 0xf8, wide
        image.rich, image.section = lambda pos: scan.Image.rich(image, pos), lambda pos: None
        self.assertEqual(raw[0x97:0x9a], bytes((0x4d,)) + b'Ri')
        return scan.Image.classify(image, 0x97, 0x9a)

    def test_a_right_checksum_is_a_field(self):
        for wide in (False, True):
            self.assertEqual(self.check(wide), 'Rich checksum boundary')

    def test_a_wrong_checksum_is_refused(self):
        for wide in (False, True):
            for damage in (2, 0x90, 0x9d):
                self.assertIsNone(self.check(wide, damage))


class CodePointer(unittest.TestCase):
    """A short label at any byte of a relocated x86 code address in read-only data is a field."""
    def check(self, target=0x1100, relocated=0x2044, label=0x645, length=2):
        text = scan.Section('.text', 0x1000, 0x400, 0x600, 0x200, 0x60000020)
        rdata = scan.Section('.rdata', 0x2000, 0x600, 0x800, 0x200, 0x40000040)
        reloc = scan.Section('.reloc', 0x3000, 0x800, 0xa00, 0x200, 0x42000040)
        raw = bytearray(0xa00)
        struct.pack_into('<I', raw, 0x644, 0x400000 + target)
        struct.pack_into('<IIHH', raw, 0x800, 0x2000, 12, 0x3000 | relocated - 0x2000, 0)
        image = FakeImage(bytes(raw), [text, rdata, reloc])
        image.base, image.dirs[5] = 0x400000, (0x3000, 12)
        try:
            return scan.Image.relocated(image, 0x2000 + label - 0x600, label, label + length)
        except ValueError:
            return False

    def test_every_place_inside_the_address_is_a_field(self):
        for label in (0x644, 0x645, 0x646):
            self.assertTrue(self.check(label=label))

    def test_anything_else_is_refused(self):
        for change in ({'target': 0x2040}, {'target': 0x9000}, {'relocated': 0x2048}, {'label': 0x647}, {'label': 0x643}, {'length': 4}):
            self.assertFalse(self.check(**change), change)


class UnwindPointer(unittest.TestCase):
    """The unwind-map address of an x86 FuncInfo record is a field, its neighbours are not."""
    def check(self, magic=0x19930522, states=2, target=0x2080, relocated=0x2048, label=0x649, length=2):
        rdata = scan.Section('.rdata', 0x2000, 0x600, 0x800, 0x200, 0x40000040)
        reloc = scan.Section('.reloc', 0x3000, 0x800, 0xa00, 0x200, 0x42000040)
        raw = bytearray(0xa00)
        struct.pack_into('<III', raw, 0x640, magic, states, 0x400000 + target)
        struct.pack_into('<IIHH', raw, 0x800, 0x2000, 12, 0x3000 | relocated - 0x2000, 0)
        image = FakeImage(bytes(raw), [rdata, reloc])
        image.base, image.dirs[5] = 0x400000, (0x3000, 12)
        return scan.Image.unwind_pointer(image, 0x2000 + label - 0x600, label, label + length)

    def test_every_place_inside_the_address_is_a_field(self):
        for label in (0x648, 0x649, 0x64a):
            self.assertTrue(self.check(label=label))

    def test_anything_else_is_refused(self):
        for change in ({'magic': 0x19930523}, {'states': 0}, {'states': 200}, {'target': 0x9000}, {'relocated': 0x204c},
                       {'label': 0x601}, {'label': 0x645}, {'label': 0x64b}, {'label': 0x64d}):
            self.assertFalse(self.check(**change), change)


class ChainedUnwind(unittest.TestCase):
    """A chained entry is a field only when it repeats an entry of the exception table."""
    def check(self, kind=4, end=0x7367, label=0x24, length=2):
        raw = bytearray(0x80)
        struct.pack_into('<III', raw, 0, 0x7334, 0x7367, 0x2040)
        struct.pack_into('<III', raw, 0x20, 0x7334, end, 0x2040)
        image = FakeImage(bytes(raw), [])
        image.records = ((0, 0x7334, 0x7367, 0x50, 0), (12, 0x7367, 0x7400, 0x20, kind))
        return scan.Image.chained(image, label, label + length)

    def test_an_address_of_a_repeated_entry_is_a_field(self):
        for label in (0x20, 0x24, 0x26, 0x28):
            self.assertTrue(self.check(label=label))

    def test_anything_else_is_refused(self):
        for change in ({'kind': 0}, {'kind': 1}, {'end': 0x7368}, {'label': 0x1f}, {'label': 0x23}, {'label': 0x2b}, {'label': 0x2c}, {'label': 0x50}):
            self.assertFalse(self.check(**change), change)


class CompressedFuncInfo(unittest.TestCase):
    """The addresses of an x64 compressed FuncInfo are fields only when the whole record proves right."""
    def check(self, flags=0x28, kind=0x0e, funclet=0x1010, states=0x2060, step=0x20, state=2, handler=0x1100,
              label=0x645, length=2):
        text = scan.Section('.text', 0x1000, 0x400, 0x600, 0x200, 0x60000020)
        rdata = scan.Section('.rdata', 0x2000, 0x600, 0x800, 0x200, 0x40000040)
        raw = bytearray(0x800)
        struct.pack_into('<II', raw, 0x600, handler, 0x2040)
        struct.pack_into('<BII', raw, 0x640, flags, 0x2049, states)
        struct.pack_into('<BBIB', raw, 0x649, 2, kind, funclet, 0x40)
        raw[0x660:0x663] = bytes((2, step, state))
        image = FakeImage(bytes(raw), [text, rdata])
        for name in ('packed', 'func_info'):
            setattr(image, name, getattr(scan.Image, name).__get__(image))
        image.records = ((0, 0x1010, 0x1020, 0, 0), (0, 0x1100, 0x1120, 0x600, 2))
        return scan.Image.action_table(image, 0x2000 + label - 0x600, length)

    def test_every_place_inside_an_address_is_a_field(self):
        for label in (0x641, 0x642, 0x643, 0x645, 0x646, 0x647, 0x64b, 0x64d):
            self.assertTrue(self.check(label=label), label)
        self.assertTrue(self.check(kind=0x0a))      # a clean-up that also names its object
        self.assertTrue(self.check(funclet=0x1031))  # a leaf thunk without an exception-directory entry

    def test_anything_else_is_refused(self):
        for change in ({'flags': 0x38}, {'funclet': 0x1011}, {'funclet': 0x2010}, {'states': 0x2070}, {'states': 0x9000},
                       {'step': 0x42}, {'state': 4}, {'handler': 0x2040}, {'label': 0x640}, {'label': 0x644},
                       {'label': 0x648}, {'label': 0x64e}, {'length': 5}):
            self.assertFalse(self.check(**change), change)

    def test_packed_numbers(self):
        for data, value in ((b'\x0e', 7), (b'\x01\x01', 64), (b'\x03\x00\x01', 0x2000), (b'\x07\x00\x00\x01', 0x100000),
                            (b'\x0f\x04\x03\x02\x01', 0x01020304)):
            image = FakeImage(data + bytes(8), [scan.Section('.rdata', 0x2000, 0, 8, 8, 0x40000040)])
            self.assertEqual(scan.Image.packed(image, 0x2000), (value, 0x2000 + len(data)))


class PrivacyScan(unittest.TestCase):
    """Only the linker's own addresses are blanked before the privacy scan; text next to them stays."""
    def test_addresses_are_blanked_and_text_stays(self):
        blank = runpy.run_path(str(HERE / 'tools' / 'release' / 'privacy_scan.py'))['without_addresses']
        rdata = scan.Section('.rdata', 0x2000, 0x600, 0x800, 0x200, 0x40000040)
        reloc = scan.Section('.reloc', 0x3000, 0x800, 0xa00, 0x200, 0x42000040)
        raw = bytearray(0xa00)
        text = 'someone' + '@' + 'example.com'
        struct.pack_into('<I', raw, 0x640, 0x402040)
        raw[0x644:0x644+len(text)] = text.encode()
        struct.pack_into('<I', raw, 0x680, 0x402040)  # not listed: stays
        # listed: 0x2040 (an address) and 0x2048 (text, not an address of this program)
        struct.pack_into('<IIHHHH', raw, 0x800, 0x2000, 16, 0x3040, 0x3048, 0, 0)
        image = FakeImage(bytes(raw), [rdata, reloc])
        image.base, image.dirs[5] = 0x400000, (0x3000, 16)
        done = blank(image.raw, image)
        self.assertEqual(done[0x640:0x644], bytes(4))
        self.assertEqual(done[0x644:0x684], image.raw[0x644:0x684])


class PicturePixels(unittest.TestCase):
    def test_only_image_data_inside_a_program_is_skipped(self):
        def chunk(name, data):
            return struct.pack('>I', len(data)) + name + data + b'\0' * 4
        raw = b'MZ text ' + scan.PNG_MAGIC + chunk(b'IHDR', b'\0' * 13) + chunk(b'IDAT', b'pixels') + chunk(b'IEND', b'') + b' text '
        (start, stop), = scan.png_pixels(raw)
        self.assertEqual(raw[start:stop], b'pixels')


class CatalogueNames(unittest.TestCase):
    """Fixmere Apps may name a program from its list; the same name in other text or another file stays blocked."""
    ENTRY = 'CPUID.CPU-Z'

    def image(self, text):
        return b'MZ' + b'\0' * 8 + text.encode('utf-16-le') + b'\0\0'

    def test_a_complete_entry_is_allowed(self):
        raw = self.image(self.ENTRY)
        self.assertEqual(scan.catalogue_names(raw, 'Support/X64/FixmereApps.exe'), ((9, 10 + 2 * len(self.ENTRY)),))

    def test_other_text_and_other_files_are_not(self):
        self.assertEqual(scan.catalogue_names(self.image('Start ' + self.ENTRY), 'Support/X64/FixmereApps.exe'), ())
        self.assertEqual(scan.catalogue_names(self.image(self.ENTRY), 'Support/X64/FixmereHome.exe'), ())
        self.assertEqual(scan.catalogue_names(self.image(self.ENTRY)[2:], 'Support/X64/FixmereApps.exe'), ())


if __name__ == '__main__':
    unittest.main(argv=sys.argv[:1])
