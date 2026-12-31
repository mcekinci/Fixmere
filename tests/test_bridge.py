import sys
import tempfile
import unittest
from pathlib import Path
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools' / 'release'))
from bridge import BRIDGE_VERSION, names, prepare
from release_checksums import verify


class BridgeTest(unittest.TestCase):
    def test_previous_channel_assets_and_signed_program_bytes(self):
        with tempfile.TemporaryDirectory() as scratch:
            source = Path(scratch) / 'release'
            destination = Path(scratch) / 'bridge'
            source.mkdir()
            for old in names(BRIDGE_VERSION):
                new = source / ('Fixmere' + old[len('Waymark'):])
                if new.suffix == '.exe':
                    new.write_bytes(b'setup bytes')
                    continue
                with ZipFile(new, 'w') as archive:
                    if '-File-Manager-' not in old:
                        archive.writestr('Fixmere.exe', b'starter bytes')
                    archive.writestr('File Manager.exe', b'files bytes')
            prepare(source, destination, BRIDGE_VERSION)
            self.assertEqual(verify(destination), 4)
            for old in names(BRIDGE_VERSION):
                target = destination / old
                if target.suffix == '.exe':
                    self.assertEqual(target.read_bytes(), b'setup bytes')
                    continue
                with ZipFile(target) as archive:
                    self.assertEqual(archive.read('File Manager.exe'), b'files bytes')
                    if '-File-Manager-' not in old:
                        self.assertEqual(archive.read('Waymark.exe'), b'starter bytes')
                        self.assertNotIn('Fixmere.exe', archive.namelist())

    def test_files_download_requires_its_starter(self):
        with tempfile.TemporaryDirectory() as scratch:
            source = Path(scratch)
            for old in names(BRIDGE_VERSION):
                target = source / ('Fixmere' + old[len('Waymark'):])
                if target.suffix == '.exe':
                    target.write_bytes(b'setup')
                else:
                    with ZipFile(target, 'w') as archive:
                        archive.writestr('Fixmere.exe', b'wrong starter for Files')
            with self.assertRaisesRegex(ValueError, 'File Manager.exe'):
                prepare(source, source / 'bridge', BRIDGE_VERSION)


if __name__ == '__main__':
    unittest.main()
