"""make_release.py -- ISO1 (docs/PORT_RELEASE.md): the folder and the zip a player gets.  python -I make_release.py BUILD OUT [--strip STRIP] [--licenses DIR]
BUILD: the CMake folder of a finished build (with game/). Refuses when a file that is not on the list below would go in: no game file, no player, ever."""
import sys, os, re, shutil, subprocess, zipfile, hashlib
A = sys.argv[1:]; opt = lambda n, d: A[A.index(n) + 1] if n in A else d
HERE = os.path.dirname(os.path.abspath(__file__)); BUILD, OUT = A[0], A[1]
STRIP = opt('--strip', 'C:/msys64/mingw64/bin/strip.exe'); LIC = opt('--licenses', 'C:/msys64/mingw64/share/licenses')
# DLL -> the package whose licence belongs to it
DLLS = {'SDL3.dll': 'SDL3', 'libfreetype-6.dll': 'freetype', 'libbrotlicommon.dll': 'brotli', 'libbrotlidec.dll': 'brotli', 'libbz2-1.dll': 'bzip2',
        'libgcc_s_seh-1.dll': 'gcc', 'libstdc++-6.dll': 'gcc', 'libglib-2.0-0.dll': 'glib2', 'libgraphite2.dll': 'graphite2', 'libharfbuzz-0.dll': 'harfbuzz',
        'libiconv-2.dll': 'libiconv', 'libintl-8.dll': 'gettext-runtime', 'libpcre2-8-0.dll': 'pcre2', 'libpng16-16.dll': 'libpng',
        'libwinpthread-1.dll': 'libwinpthread', 'zlib1.dll': 'zlib'}
game = os.path.join(BUILD, 'game')
ver = re.search(r'kVersion = "([^"]+)"', open(os.path.join(HERE, '..', 'app', 'game_app.cpp'), encoding='utf-8').read()).group(1)
name = 'PandorasBoxPort-%s-win64' % ver
to = os.path.join(OUT, name)
if os.path.exists(to): sys.exit('make_release: %s exists already' % to)
os.makedirs(os.path.join(to, 'licenses'))
for f in sorted(os.listdir(game)):
    p = os.path.join(game, f)
    if f in ('pb_game.exe', 'pb_video.dll') or f in DLLS: shutil.copyfile(p, os.path.join(to, f))
    elif f == 'COPYING.LGPLv2.1' or f == 'LICENSE-pb_video.txt': shutil.copyfile(p, os.path.join(to, 'licenses', f))
    else: sys.exit('make_release: %s is not on the list of what may go out' % f)
subprocess.run([STRIP, os.path.join(to, 'pb_game.exe')], check=True)
for pkg in sorted({v for k, v in DLLS.items() if os.path.exists(os.path.join(to, k))}):
    src = os.path.join(LIC, pkg)
    if not os.path.isdir(src) or not os.listdir(src): sys.exit('make_release: no licence text for ' + pkg)
    shutil.copytree(src, os.path.join(to, 'licenses', pkg))
shutil.copyfile(os.path.join(HERE, '..', 'app', 'LICENSE-start_font.txt'), os.path.join(to, 'licenses', 'LICENSE-start_font.txt'))   # ISO2: built into pb_game.exe
for n in ('ogg', 'vorbis'): shutil.copyfile(os.path.join(HERE, '..', 'third_party_port', 'xiph', 'COPYING.' + n), os.path.join(to, 'licenses', 'COPYING.' + n))   # OGG1: built in
t = open(os.path.join(HERE, 'README.txt'), encoding='utf-8').read().replace('@VERSION@', ver)
open(os.path.join(to, 'README.txt'), 'w', encoding='utf-8', newline='\r\n').write(t)
open(os.path.join(to, 'Start with test players.cmd'), 'w', newline='\r\n').write('@start "" "%~dp0pb_game.exe" --test\n')
for v, n in (('wide', 'Start in the wide view'), ('original', 'Start in the original view')):
    open(os.path.join(to, n + '.cmd'), 'w', newline='\r\n').write('@start "" "%%~dp0pb_game.exe" --view %s\n' % v)
z = os.path.join(OUT, name + '.zip')
with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as f:
    for r, _, n in os.walk(to):
        for x in sorted(n): f.write(os.path.join(r, x), os.path.relpath(os.path.join(r, x), OUT))
print('%s  %.1f MB  sha1 %s' % (z, os.path.getsize(z) / 1e6, hashlib.sha1(open(z, 'rb').read()).hexdigest()))
