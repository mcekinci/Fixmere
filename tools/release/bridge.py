"""Prepare the old-channel downloads with the exact binaries from the signed new release."""
from argparse import ArgumentParser
from copy import copy
from pathlib import Path
import shutil
import sys
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from release_checksums import write

BRIDGE_VERSION = '0.9.9.6'
PACKAGE_LIMIT = 128 * 1024 * 1024


def names(version):
    return [f'Waymark-{edition}-{version}{suffix}' for edition, suffix in (
        ('Suite', '.zip'), ('Setup', '.exe'), ('Portable-Plain', '.zip'), ('File-Manager', '.zip'))]


def prepare(source, destination, version):
    if version != BRIDGE_VERSION:
        raise ValueError('The update bridge is only for 0.9.9.6')
    destination.mkdir()
    for old in names(version):
        new = source / ('Fixmere' + old[len('Waymark'):])
        target = destination / old
        if target.suffix == '.exe':
            shutil.copyfile(new, target)
        elif '-File-Manager-' in old:
            with ZipFile(new) as incoming:
                starters = [entry for entry in incoming.infolist()
                            if entry.filename.casefold() == 'file manager.exe']
                if len(starters) != 1 or starters[0].filename != 'File Manager.exe' or not starters[0].file_size:
                    raise ValueError('Missing unique File Manager.exe starter')
                if incoming.testzip() is not None:
                    raise ValueError(f'Invalid bridge archive: {old}')
            shutil.copyfile(new, target)
        else:
            with ZipFile(new) as incoming, ZipFile(target, 'x') as outgoing:
                entries = incoming.infolist()
                if any(entry.filename.casefold() == 'waymark.exe' for entry in entries):
                    raise ValueError('Old starter already present in the new download')
                starters = [entry for entry in entries if entry.filename.casefold() == 'fixmere.exe']
                if len(starters) != 1 or starters[0].filename != 'Fixmere.exe' or not starters[0].file_size:
                    raise ValueError('Missing unique Fixmere starter')
                for entry in entries:
                    info = copy(entry)
                    with incoming.open(entry) as original:
                        if entry.filename == 'Fixmere.exe':
                            info.filename = 'Waymark.exe'
                        with outgoing.open(info, 'w') as packaged:
                            shutil.copyfileobj(original, packaged)
            with ZipFile(target) as check:
                if 'Waymark.exe' not in check.namelist() or check.testzip() is not None:
                    raise ValueError(f'Invalid bridge archive: {old}')
        if not 0 < target.stat().st_size <= PACKAGE_LIMIT:
            raise ValueError(f'Old updater cannot download {old}')
    write(destination)


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('destination', type=Path)
    parser.add_argument('version')
    args = parser.parse_args()
    prepare(args.source, args.destination, args.version)
