"""Refuse a shipped program that would take a Windows DLL from its own folder (linked without /dependentloadflag:0x800)."""
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pe_binary import PE, imports

SYSTEM32 = 0x800


def problem(pe):
    rva, _ = pe.dirs[10]
    field = 78 if pe.is64 else 54  # IMAGE_LOAD_CONFIG_DIRECTORY.DependentLoadFlags
    if rva:
        config = pe.offset(rva)
        if pe.u32(config) < field + 2:
            return 'load configuration without DependentLoadFlags'
        found = pe.u16(config + field)
        return None if found == SYSTEM32 else f'DependentLoadFlags is {found:#x}, not {SYSTEM32:#x}'
    # The small launcher has no C runtime and no load configuration. Windows itself has KERNEL32 loaded already.
    names = {pe.cstr(struct.unpack('<5I', row)[3]).upper() for row in imports(pe)[1]}
    return None if names <= {'KERNEL32.DLL'} and not pe.dirs[13][0] else f'no load configuration, and it imports {sorted(names)}'


def shipped():
    from release_env import out, packed, stage, work
    programs = sorted(p for p in (stage / 'Runtime').rglob('*.exe') if p.name != 'PawnIO_setup.exe')  # signed by its maker
    if not programs:
        raise SystemExit('No staged programs')
    return programs + [work / 'Plain-Fixmere.exe', packed / 'Fixmere.exe', packed / 'File Manager.exe', packed / 'Suite Files.exe',
                       out / 'Tests/Fixmere-Setup.exe', out / 'Tests/Uninstall Fixmere.exe']


if __name__ == '__main__':
    programs = [Path(name) for name in sys.argv[1:]] or shipped()
    failed = [f'{path}: {why}' for path in programs if (why := problem(PE(path)))]
    if failed:
        raise SystemExit('\n'.join(failed))
    print(len(programs), 'programs take Windows DLLs only from System32')
