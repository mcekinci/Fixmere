"""Build and run every Fixmere Startup test of one architecture: python startup-suites.py X64|X86 <output folder>.
Each test gets its own TEMP and LOCALAPPDATA, so none can reach the settings of the person who builds."""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

suite = Path(__file__).resolve().parents[2]
app = suite / 'Apps/startup-process'
arch, out = sys.argv[1].upper(), Path(sys.argv[2]).resolve()
vc = {'X64': 'amd64', 'X86': 'x86'}[arch]
# Not part of Startup, or only compiled: process-ui has its own runner (run.cmd).
skip = {'process-ui', 'process-provider', 'environment-layout-spike'}
tests = sorted(p for p in app.rglob('*_tests.cpp') if p.relative_to(app).parts[0] not in skip)
text = (suite / 'tools/release/build-startup.cmd').read_text()
backend = [str((app / 'integration' / name).resolve()) for name in re.findall(r'\S+\.cpp', text) if name != 'startup_main.cpp']
if len(tests) < 24 or len(backend) < 20:
    sys.exit(f'Startup tests or sources are missing: {len(tests)} tests, {len(backend)} sources')
out.mkdir(parents=True, exist_ok=True)


def run(command, log, cwd=suite, env=None, timeout=300):
    with open(log, 'wb') as stream:
        try:
            return subprocess.run(command, cwd=cwd, env=env, stdout=stream, stderr=subprocess.STDOUT, timeout=timeout).returncode
        except subprocess.TimeoutExpired:
            return 'timeout'


environment = subprocess.run(f'cmd /s /c ""{suite / "tools/vcvars.cmd"}" {vc} >nul && set"', capture_output=True, encoding='mbcs', check=True).stdout
build_env = dict(line.split('=', 1) for line in environment.splitlines() if '=' in line and not line.startswith('='))
os.environ['PATH'] = build_env.get('PATH') or build_env['Path']
flags = ['/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/utf-8', '/DUNICODE', '/D_UNICODE', f'/I{suite / "src"}']
objects = out / 'backend'
objects.mkdir(exist_ok=True)
if run(['cl', *flags, '/MP', '/c', *backend, f'/Fo{objects}\\'], out / 'backend.log', env=build_env) != 0:
    sys.exit((out / 'backend.log').read_text(errors='replace'))
library = out / 'backend.lib'
if run(['lib', '/nologo', f'/out:{library}', *map(str, objects.glob('*.obj'))], out / 'lib.log', env=build_env) != 0:
    sys.exit((out / 'lib.log').read_text(errors='replace'))
needs_folder = {'recovery_store_tests', 'registry_action_tests', 'folder_actions_tests'}


def one(source):
    name = source.stem
    box = out / name
    box.mkdir(exist_ok=True)
    exe = box / f'{name}.exe'
    # This one replaces Windows' own file and security calls inside the code it tests.
    faked = ['/FIfolder_copy_fixture.hpp', *(str(app / 'folders' / part) for part in ('startup_folder_actions.cpp', 'startup_folders.cpp'))] if name == 'folder_actions_tests' else []
    built = run(['cl', *flags, *faked, str(source), f'/Fo{box}\\', f'/Fe{exe}', '/link', str(library), 'uuid.lib', 'version.lib'], box / 'build.log', cwd=source.parent, env=build_env)
    if built != 0:
        return name, 'build', (box / 'build.log').read_text(errors='replace')
    # Short: recovery folders come close to the 260-character path limit. A plain folder: mkdtemp sets its own permissions, which the move tests compare.
    private = Path(tempfile.gettempdir()) / f'fxs{os.getpid()}-{tests.index(source)}'
    private.mkdir()
    try:
        for folder in ('temp', 'local', 'work'):
            (private / folder).mkdir()
        env = dict(os.environ, TEMP=str(private / 'temp'), TMP=str(private / 'temp'), LOCALAPPDATA=str(private / 'local'))
        arguments = [str(private / 'work')] if name in needs_folder else [sys.executable] if name == 'version_tests' else []
        result = run([str(exe), *arguments], box / 'run.log', cwd=box, env=env, timeout=120)
    finally:
        shutil.rmtree(private, ignore_errors=True)
    return name, result, (box / 'run.log').read_text(errors='replace')


failed = 0
with ThreadPoolExecutor(4) as pool:
    for name, result, log in pool.map(one, tests):
        failed += result != 0
        print(f'{arch} {"PASS" if result == 0 else "FAIL"} startup {name} exit={result}', flush=True)
        if result != 0:
            print('\n'.join(log.splitlines()[-8:]), flush=True)
print(f'{arch} {len(tests) - failed}/{len(tests)} Startup tests passed')
sys.exit(bool(failed))
