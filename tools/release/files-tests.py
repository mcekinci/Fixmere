"""Build and run the Fixmere Files window and archive tests:
python files-tests.py X64|X86 <folder with the Files .obj files> <output folder> <7z.dll of that architecture>.
The window tests compile app.cpp or tools.cpp themselves and take the rest of Files from its own objects. Each runs with its own TEMP and LOCALAPPDATA."""
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

suite = Path(__file__).resolve().parents[2]
arch, objects, out = sys.argv[1].upper(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
vc = {'X64': 'amd64', 'X86': 'x86'}[arch]
out.mkdir(parents=True, exist_ok=True)
text = subprocess.run(f'cmd /s /c ""{suite / "tools/vcvars.cmd"}" {vc} >nul && set"', capture_output=True, encoding='mbcs', check=True).stdout
env = dict(line.split('=', 1) for line in text.splitlines() if '=' in line and not line.startswith('='))
path = env.get('PATH') or env['Path']
cl, lib = shutil.which('cl', path=path), shutil.which('lib', path=path)
names = ('core', 'transfer', 'folder_sizes', 'settings', 'shell_integration', 'archive_engine', 'file_commands', 'tools', 'toolkit', 'selftest', 'icons', 'system_overview')
library = out / 'files.lib'
subprocess.run([lib, '/nologo', f'/out:{library}', *(str(objects / f'{name}.obj') for name in names)], env=env, check=True)
common_controls = ("/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' "
                   "processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'")
libraries = 'user32 gdi32 comdlg32 shell32 ole32 advapi32 comctl32 shlwapi uuid version'.split()
engine = Path(sys.argv[4]).resolve()

def run(test):
    box = out / test
    box.mkdir(exist_ok=True)
    subprocess.run([cl, '/nologo', '/utf-8', '/std:c++17', '/EHsc', '/O1', '/MT', '/DUNICODE', '/D_UNICODE', '/D_WIN32_WINNT=0x0601',
                    '/DFIXMERE_SYSTEM_OVERVIEW', f'/Fo{box}\\', f'/Fe{box / test}.exe', f'tests\\{test}.cpp', '/link',
                    *([] if test == 'archive_engine_recovery_tests' else [str(library)]), # it includes archive_engine.cpp itself
                    *(f'{name}.lib' for name in libraries), '/SUBSYSTEM:CONSOLE', '/MANIFEST:EMBED', common_controls],
                   cwd=suite / 'FixmereFiles', env=env, check=True)
    with tempfile.TemporaryDirectory(prefix='fxf', ignore_cleanup_errors=True) as private:
        own = dict(env, LOCALAPPDATA=private, TEMP=private, TMP=private)
        try:
            result = subprocess.run([str(box / f'{test}.exe'), *([private, str(engine)] if test.startswith('archive_engine') else [])], cwd=box, env=own, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace', timeout=90)
            code, log = result.returncode, result.stdout
        except subprocess.TimeoutExpired:
            code, log = 'timeout', ''
    line = f'{arch} {"PASS" if code == 0 else "FAIL"} files {test} exit={code}'
    return code == 0, line if code == 0 else line + '\n' + '\n'.join(line for line in log.splitlines() if not line.startswith('PASS'))[-1500:]

with ThreadPoolExecutor(3) as pool:
    results = [(print(text, flush=True), ok)[1] for ok, text in pool.map(run, ('archive_ui_tests', 'icon_pixels_test', 'rename_ui_test', 'tools_ui_test', 'archive_engine_tests', 'archive_engine_recovery_tests', 'list_speed_test', 'cloud_folder_test'))]
sys.exit(not all(results))
