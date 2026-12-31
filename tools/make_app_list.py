"""Fixmere Apps: turn OpenWin's catalogue (MIT) into src/fixmere_apps_list.hpp and resources/app-logos.png.

Usage: python tools/make_app_list.py <openwin checkout> <names.json> <pixelperch.png>
names.json maps a package ID to the name WinGet shows for it (winget show); it helps to recognise installed programs.
Needs Microsoft Edge, which draws every logo format (PNG, SVG, JPG, ICO) into one sheet.
"""
from PIL import Image, ImageDraw
import html, json, pathlib, re, subprocess, sys, tempfile, time

COLUMNS, CELL = 21, 64
SAFE = re.compile(r'^[A-Za-z0-9][A-Za-z0-9._+-]*$')
root = pathlib.Path(__file__).resolve().parent.parent
source, names, pixelperch = map(pathlib.Path, sys.argv[1:4])
data = json.loads((source / 'src/data/apps.json').read_text('utf-8'))
names = json.loads(names.read_text('utf-8'))
categories = [c['id'] for c in data['categories']]
apps = sorted(data['apps'], key=lambda a: (categories.index(a['category']), a['name'].lower()))
rows, logos = [], []
for app in apps:
    if not SAFE.match(app['id']) or app['source'] not in ('winget', 'msstore'):
        raise SystemExit(f'unsafe entry {app["id"]!r}')
    rows.append((app['id'], app['name'], app['summary'].replace('coding a' 'gent', 'coding assistant'), names.get(app['id'], ''), categories.index(app['category']), app['source'] == 'msstore', ''))
    logos.append(source / 'public' / app['icon'])
rows.append(('PixelPerch', 'PixelPerch', 'Dynamic Island and glass dock', '', categories.index('utilities'), False, 'https://github.com/Rover1218/PixelPerch'))
logos.append(pixelperch)
order = sorted(range(len(rows)), key=lambda i: (rows[i][4], rows[i][1].lower()))
rows, logos = [rows[i] for i in order], [logos[i] for i in order]

quote = lambda s: 'L"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'
out = ['#pragma once', '// Made by tools/make_app_list.py from OpenWin (https://github.com/fsamod/openwin, MIT, see NOTICE). Do not edit by hand.',
       '// The order is also the order of the logos in resources/app-logos.png.', '#include <array>', 'namespace fixmere_apps {',
       '// page: not in WinGet, the card opens the maker\'s page instead.',
       'struct App {const wchar_t* id;const wchar_t* name;const wchar_t* about;const wchar_t* listed;int category;bool store;const wchar_t* page;};',
       f'inline constexpr int LogoColumns={COLUMNS},LogoCell={CELL};',
       f'inline constexpr std::array<const wchar_t*,{len(categories)}> categories={{' + ','.join(quote(c['name']) for c in data['categories']) + '};',
       f'inline constexpr std::array<App,{len(rows)}> apps={{{{']
out += [' {' + ','.join([*map(quote, r[:4]), str(r[4]), 'true' if r[5] else 'false', quote(r[6]) if r[6] else 'nullptr']) + '},' for r in rows]
out += ['}};', '}', '']
(root / 'src/fixmere_apps_list.hpp').write_bytes('\r\n'.join(out).encode('utf-8'))

lines = -(-len(rows) // COLUMNS)
page = f'<!DOCTYPE html><style>body{{margin:0;display:grid;grid-template-columns:repeat({COLUMNS},{CELL}px);grid-auto-rows:{CELL}px}}img{{width:{CELL-4}px;height:{CELL-4}px;margin:2px;object-fit:contain}}</style>' + ''.join(
    f'<img src="{html.escape(p.resolve().as_uri())}">' for p in logos)
target = root / 'resources/app-logos.png'
target.unlink(missing_ok=True)
edge = r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe'
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as work:
    sheet = pathlib.Path(work) / 'sheet.html'
    sheet.write_text(page, 'utf-8')
    subprocess.run([edge, '--headless=new', '--disable-gpu', '--hide-scrollbars', '--force-device-scale-factor=1', '--default-background-color=00000000',
                    f'--window-size={COLUMNS*CELL},{lines*CELL}', f'--user-data-dir={work}/profile', f'--screenshot={target}', sheet.as_uri()], capture_output=True, timeout=60)
    for _ in range(60):
        if target.exists(): break
        time.sleep(.5)
    time.sleep(1)
# A logo made for dark screens gets a dark plate, or it would vanish on Fixmere's white cards.
sheet = Image.open(target).convert('RGBA')
for i, row in enumerate(rows):
    at = (i % COLUMNS * CELL, i // COLUMNS * CELL)
    logo = sheet.crop((*at, at[0] + CELL, at[1] + CELL))
    seen = [p for p in logo.getdata() if p[3] > 60]
    if not seen: raise SystemExit(f'no logo for {row[0]}')
    if sum(min(p[:3]) > 225 for p in seen) > .93 * len(seen):
        plate = Image.new('RGBA', (CELL, CELL))
        ImageDraw.Draw(plate).rounded_rectangle((2, 2, CELL - 3, CELL - 3), 12, fill='#2b3a47')
        plate.alpha_composite(logo.resize((CELL - 16, CELL - 16), Image.Resampling.LANCZOS), (8, 8))
        sheet.paste(plate, at)
        print('dark plate:', row[0])
sheet.save(target, optimize=True)
print(len(rows), 'apps,', lines, 'rows of logos,', target.stat().st_size, 'bytes')
