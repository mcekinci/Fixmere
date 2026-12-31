"""Map the ordinary portable files to the verified cabinet input inventory."""
import json
from release_env import packed, stage, work


def members():
    rows = json.loads((packed / 'payload-manifest.json').read_text(encoding='utf-8'))
    files = {row['path']: stage / 'Runtime' / row['path'] for row in rows}
    required = {'Apps/Legacy/X64/FixmereHome.exe', 'Apps/Legacy/X86/FixmereHome.exe'}
    if not required <= files.keys() or any(name.casefold() == 'fixmere.exe' for name in files):
        raise ValueError('Invalid plain portable runtime layout')
    return {'Fixmere.exe': work / 'Plain-Fixmere.exe', **files}
