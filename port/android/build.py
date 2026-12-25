"""build.py (AND1, docs/PORT_ANDROID.md): Pandora's Box Port for Android. Nothing is downloaded except Gradle's own plugin (from Google and Maven Central).

    python -I port/android/build.py deps      SDL3, FreeType, libpng and FFmpeg, once for each architecture -> TOOLS/prefix/<abi>
    python -I port/android/build.py native    the port itself -> build/AND1/native/<abi>, the three libraries of the APK -> build/AND1/jni/<abi>
    python -I port/android/build.py apk       icon, licences, Gradle -> build/AND1/test.apk (arm64-v8a) and test-x86_64.apk (the emulator); refused when a foreign file is in it
    python -I port/android/build.py all

Options: --abi arm64-v8a (one architecture), --jobs N (3), --target NAME (native: another CMake target, for example pb_m2_test).
Folders (environment): PB_MAIN (the main folder with third_party/), PB_ANDROID (D:/pandora-android: sources, Gradle, everything big),
ANDROID_SDK, ANDROID_NDK, PB_JAVA (JDK 17), PB_FFMPEG_TAR. The SDK is only read: Gradle may not install anything into it.
"""
import argparse, glob, hashlib, os, re, runpy, secrets, shutil, subprocess, sys, tempfile, time, zipfile

HERE = os.path.dirname(os.path.abspath(__file__)).replace('\\', '/')
PORT = os.path.dirname(HERE)
REPO = os.path.dirname(PORT)
E = os.environ.get
MAIN = E('PB_MAIN', REPO).replace('\\', '/')
TOOLS = E('PB_ANDROID', 'D:/pandora-android').replace('\\', '/')
SDK = E('ANDROID_SDK', E('LOCALAPPDATA', '') + '/Android/Sdk').replace('\\', '/')
NDK = E('ANDROID_NDK', SDK + '/ndk/27.2.12479018').replace('\\', '/')
JAVA = E('PB_JAVA', 'C:/Android/jdk').replace('\\', '/')
FFMPEG_TAR = E('PB_FFMPEG_TAR', MAIN + '/build/MOV1/ffmpeg-7.1.tar.xz').replace('\\', '/')
MSYS = E('MSYS2_ROOT', 'C:/msys64').replace('\\', '/')
CMAKE, NINJA = (shutil.which(n) or '%s/mingw64/bin/%s.exe' % (MSYS, n) for n in ('cmake', 'ninja'))
SDL, FREETYPE, PNG, GRADLE = (TOOLS + '/' + n for n in ('SDL3-3.4.18', 'freetype-2.15.0', 'libpng-1.6.59', 'gradle-8.12'))
OUT = REPO + '/build/AND1'
ABIS = ['arm64-v8a', 'x86_64']
API = 26   # Android 8
LIBS = ['libSDL3.so', 'libmain.so', 'libpb_video.so', 'libpb_hd.so']
NCNN = TOOLS + '/hdtest/ncnn/ncnn-20261020-android-vulkan'
# HDP1 (docs/PORT_HDPHONE.md): the two upscaling models (Real-ESRGAN, BSD 3-Clause), exactly these files. No picture is in them
MODELS_FROM = E('PB_HD_MODELS', TOOLS + '/hdtest/models').replace('\\', '/')
MODELS = {'realesr-animevideov3-x4.param': '850a248e7c14c27e5bd8cf7265113a9441036a7db63963bb8aa5169d788a435e',
          'realesr-animevideov3-x4.bin': '548a36f9c3f4ab8da56cd3b13badf23968bee207b396dad14d04b830e5f2ab2d',
          'realesrgan-x4plus.param': '35330ececcea33b6c397a72548e788d5d53becee4734c50b7fada36e89f10a86',
          'realesrgan-x4plus.bin': '713ee713b0353afaa27976f0563a64a5043bd70b9bd8936c2e26e25ebcdbcddf'}
FL = 0x08000000 if os.name == 'nt' else 0   # no console window


def run(cmd, log, env=None, cwd=None):
    os.makedirs(os.path.dirname(log), exist_ok=True)
    with open(log, 'a', encoding='utf-8') as f:
        f.write('$ ' + ' '.join(cmd) + '\n')
        f.flush()
        rc = subprocess.call(cmd, stdout=f, stderr=subprocess.STDOUT, env=env, cwd=cwd, creationflags=FL)
    if rc:
        print(''.join(open(log, encoding='utf-8', errors='replace').readlines()[-40:]))
        sys.exit('failed (%d): %s\nlog: %s' % (rc, ' '.join(cmd[:4]), log))


def fresh(log):
    if os.path.exists(log): os.remove(log)
    return log


def cmake(source, build, abi, defs, log, jobs, targets=(), install=False):
    run([CMAKE, '-S', source, '-B', build, '-G', 'Ninja', '-DCMAKE_MAKE_PROGRAM=' + NINJA, '-DCMAKE_TOOLCHAIN_FILE=%s/build/cmake/android.toolchain.cmake' % NDK,
         '-DANDROID_ABI=' + abi, '-DANDROID_PLATFORM=android-%d' % API, '-DANDROID_STL=c++_static', '-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON',
         '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_FIND_ROOT_PATH=%s/prefix/%s' % (TOOLS, abi)] + defs, log)
    run([CMAKE, '--build', build, '-j', str(jobs)] + (['--target'] + list(targets) if targets else []), log)
    if install: run([CMAKE, '--install', build], log)


def deps(abi, jobs):
    prefix = '%s/prefix/%s' % (TOOLS, abi)
    for name, source, defs in (
            ('sdl3', SDL, ['-DSDL_SHARED=ON', '-DSDL_STATIC=OFF', '-DSDL_TEST_LIBRARY=OFF', '-DSDL_TESTS=OFF', '-DSDL_ANDROID_JAR=OFF']),
            ('libpng', PNG, ['-DPNG_SHARED=OFF', '-DPNG_STATIC=ON', '-DPNG_TESTS=OFF', '-DPNG_TOOLS=OFF', '-DCMAKE_POSITION_INDEPENDENT_CODE=ON']),
            ('freetype', FREETYPE, ['-DBUILD_SHARED_LIBS=OFF', '-DCMAKE_POSITION_INDEPENDENT_CODE=ON'] + ['-DFT_DISABLE_%s=ON' % n for n in ('ZLIB', 'BZIP2', 'PNG', 'HARFBUZZ', 'BROTLI')])):
        cmake(source, '%s/work/%s/%s' % (TOOLS, abi, name), abi, ['-DCMAKE_INSTALL_PREFIX=' + prefix] + defs, fresh('%s/logs/%s_%s.log' % (TOOLS, name, abi)), jobs, install=True)
        print('%s: %s' % (abi, name), flush=True)
    if not os.path.exists(prefix + '/ffmpeg/lib/libavcodec.a'):
        run([MSYS + '/usr/bin/bash.exe' if os.name == 'nt' else 'bash', PORT + '/video/build-ffmpeg.sh', FFMPEG_TAR, prefix + '/ffmpeg', str(jobs)],
            fresh('%s/logs/ffmpeg_%s.log' % (TOOLS, abi)), dict(os.environ, ANDROID_NDK=NDK, ANDROID_ABI=abi, PATH=MSYS + '/usr/bin;' + os.environ['PATH'] if os.name == 'nt' else os.environ['PATH']))
    print('%s: ffmpeg' % abi, flush=True)


def native(abi, jobs, targets):
    build, prefix = '%s/native/%s' % (OUT, abi), '%s/prefix/%s' % (TOOLS, abi)
    log = fresh('%s/logs/native_%s.log' % (OUT, abi))
    # x86_64 is only for the emulator, whose software processor reads 16 bytes where the instruction cvtps2pd reads 8: at the end of a page the app died
    # (TCH2, docs/PORT_ANDROID.md). Without vector code the compiler does not use it. The phone's build is as it was
    flat = ['-DCMAKE_CXX_FLAGS=', '-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG -fno-vectorize -fno-slp-vectorize'] if abi == 'x86_64' else []   # (behind -O3, which would switch it on again)
    cmake(PORT, build, abi, ['-DPB_MAIN_ROOT=' + MAIN, '-DPB_FFMPEG_ROOT=' + prefix + '/ffmpeg', '-DPB_NCNN=%s/%s' % (NCNN, abi)] + flat, log, jobs, targets or ['pb_game', 'pb_video', 'pb_hdservice'])
    warnings = sorted(set(re.findall(r'^.*warning: .*$', open(log, encoding='utf-8', errors='replace').read(), re.M)))
    print('%s: built, %d warnings%s' % (abi, len(warnings), ''.join('\n  ' + w for w in warnings)), flush=True)
    if targets: return
    to = '%s/jni/%s' % (OUT, abi)
    shutil.rmtree(to, ignore_errors=True)
    os.makedirs(to)
    strip = glob.glob(NDK + '/toolchains/llvm/prebuilt/*/bin/llvm-strip*')[0]   # (the libraries with their symbols stay in build/AND1/native: llvm-symbolizer)
    for n in LIBS: run([strip, '--strip-unneeded', '-o', to + '/' + n, (prefix + '/lib/' if n == 'libSDL3.so' else build + '/game/') + n], log)


def version():
    return re.search(r'kVersion = "([0-9.]+)"', open(PORT + '/app/game_app.cpp', encoding='utf-8').read()).group(1)


def icons(res):
    """the program's own icon (app/make_icon.py draws it) as an adaptive icon"""
    with tempfile.TemporaryDirectory() as t:
        argv, sys.argv = sys.argv, ['make_icon.py', t + '/x.ico']
        try: im = runpy.run_path(PORT + '/app/make_icon.py')['im']
        finally: sys.argv = argv
    from PIL import Image
    for name, px in (('mdpi', 108), ('hdpi', 162), ('xhdpi', 216), ('xxhdpi', 324), ('xxxhdpi', 432)):
        canvas, s = Image.new('RGBA', (px, px), (0, 0, 0, 0)), round(px * .60)   # (the launcher may cut everything outside the middle 66 of 108)
        canvas.alpha_composite(im.resize((s, s), Image.LANCZOS), ((px - s) // 2, (px - s) // 2))
        os.makedirs('%s/mipmap-%s' % (res, name), exist_ok=True)
        canvas.save('%s/mipmap-%s/ic_launcher_foreground.png' % (res, name))


LICENCES = {'libogg.txt': PORT + '/third_party_port/xiph/COPYING.ogg', 'libvorbis.txt': PORT + '/third_party_port/xiph/COPYING.vorbis', 'SDL3.txt': SDL + '/LICENSE.txt', 'FreeType.txt': FREETYPE + '/docs/FTL.TXT', 'libpng.txt': PNG + '/LICENSE', 'libjpeg-6a.txt': MAIN + '/third_party/jpeg6a/jpeg-6a/README',
            'FFmpeg-pb_video.txt': PORT + '/video/LICENSE-pb_video.txt', 'FFmpeg-LGPL-2.1.txt': PORT + '/video/COPYING.LGPLv2.1',
            'start_font-OFL.txt': PORT + '/app/LICENSE-start_font.txt', 'zlib.txt': None, 'ncnn.txt': PORT + '/hd/licences/ncnn.txt', 'glslang.txt': PORT + '/hd/licences/glslang.txt', 'Real-ESRGAN.txt': PORT + '/hd/licences/Real-ESRGAN.txt'}


def licences(to):
    os.makedirs(to, exist_ok=True)
    for n, source in LICENCES.items():
        if source: shutil.copyfile(source, to + '/' + n)
    h = open(NDK + '/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/include/zlib.h', encoding='latin1').read()   # (zlib's licence stands at the top of its header)
    text = h[h.index('/*') + 2:h.index('*/')]
    if 'Permission is granted' not in text: sys.exit('no licence text for zlib')
    open(to + '/zlib.txt', 'w', encoding='utf-8').write(text.strip() + '\n')


def models(to):
    os.makedirs(to, exist_ok=True)
    for n, sha in MODELS.items():
        b = open(MODELS_FROM + '/' + n, 'rb').read()
        if hashlib.sha256(b).hexdigest() != sha: sys.exit('not the model that was tested: ' + n)
        open(to + '/' + n, 'wb').write(b)


def signing_key():
    """the one test key, outside the repository: a new build then installs over the old one and the saves stay. Made once; never lose it"""
    d = TOOLS + '/signing'
    if d.lower().startswith(REPO.lower() + '/'): sys.exit('the key must lie outside the repository')
    props = d + '/test-key.properties'
    if not os.path.exists(props):
        os.makedirs(d, exist_ok=True)
        password = secrets.token_hex(16)
        subprocess.run([JAVA + '/bin/keytool', '-genkeypair', '-keystore', d + '/test-key.p12', '-storetype', 'PKCS12', '-alias', 'test', '-keyalg', 'RSA', '-keysize', '3072', '-validity', '14000',
                        '-dname', 'CN=PB Port test builds', '-storepass:env', 'PB_KEYPASS'], check=True, env=dict(os.environ, PB_KEYPASS=password), creationflags=FL)
        open(props, 'w', encoding='ascii').write('file=%s/test-key.p12\nalias=test\npassword=%s\n' % (d, password))
    return props


ALLOWED = [r'AndroidManifest\.xml', r'resources\.arsc', r'classes\d*\.dex', r'META-INF/(MANIFEST\.MF|TEST\.(SF|RSA)|com/android/build/gradle/app-metadata\.properties)',
           r'res/[A-Za-z0-9_\-/]+\.(xml|png)', r'lib/%s/(' + '|'.join(re.escape(n) for n in LIBS) + r')'] + ['assets/licences/' + re.escape(n) for n in LICENCES] + ['assets/models/' + re.escape(n) for n in MODELS]


PRIVATE = re.compile(rb'(?i)(?:[a-z]:|/[a-z])[/\\](?:users|pandora)[a-z0-9_\-]*[/\\][\x21-\x7e]{0,60}')   # paths of the machine it was built on (the user's name is in them)


def check_apk(path, abi):
    """NO GAME FILE IN THE APK, EVER: only names on the list, no listed file larger than it can be, no file equal to one of the disc (where the disc is at hand). -> what is wrong"""
    bad, names, disc = [], set(), {}
    for r, _, files in os.walk(MAIN + '/cd'):
        for n in files:
            p = os.path.join(r, n)
            if os.path.getsize(p): disc.setdefault(os.path.getsize(p), []).append(p)
    sha = lambda b: hashlib.sha256(b).digest()
    with zipfile.ZipFile(path) as z:
        for i in z.infolist():
            names.add(i.filename)
            for m in sorted(set(PRIVATE.findall(z.read(i)))): bad.append('a folder of this machine in %s: %s' % (i.filename, m.decode('latin1')))
            most = 16 << 20 if i.filename.startswith('lib/') else 8 << 20 if i.filename.startswith('classes') else 256 << 10
            if i.filename.startswith('assets/models/') and sha(z.read(i)).hex() == MODELS.get(i.filename[14:]): most = i.file_size
            if not any(re.fullmatch(a.replace('%s', re.escape(abi)), i.filename) for a in ALLOWED): bad.append('not on the list: ' + i.filename)
            elif i.file_size > most: bad.append('too large: %s (%d bytes)' % (i.filename, i.file_size))
            for p in disc.get(i.file_size, []):
                if sha(z.read(i)) == sha(open(p, 'rb').read()): bad.append('a file of the disc: %s = %s' % (i.filename, os.path.basename(p)))
    for n in ['lib/%s/%s' % (abi, n) for n in LIBS] + ['assets/licences/' + n for n in LICENCES] + ['assets/models/' + n for n in MODELS]:
        if n not in names: bad.append('missing: ' + n)
    if not bad: print('%s: %d files, all on the list, none equal to one of the %d files of the disc' % (os.path.basename(path), len(names), sum(map(len, disc.values()))))
    return bad


def apk(abis):
    generated = OUT + '/generated'
    shutil.rmtree(generated, ignore_errors=True)
    icons(generated + '/res')
    licences(generated + '/assets/licences')
    models(generated + '/assets/models')
    env = dict(os.environ, JAVA_HOME=JAVA, ANDROID_HOME=SDK, ANDROID_SDK_ROOT=SDK, GRADLE_USER_HOME=TOOLS + '/gradle-home', ANDROID_USER_HOME=TOOLS + '/android-home')
    os.makedirs(env['ANDROID_USER_HOME'], exist_ok=True)
    key, code = signing_key(), int(time.time() // 60)   # (the version code: minutes since 1970, so every build is newer than the one before)
    for abi in abis:
        to = OUT + ('/test.apk' if abi == 'arm64-v8a' else '/test-%s.apk' % abi)
        if os.path.exists(to): os.remove(to)
        made = '%s/gradle/%s/outputs/apk/debug' % (OUT, abi)
        shutil.rmtree(made, ignore_errors=True)
        run([GRADLE + '/bin/gradle' + ('.bat' if os.name == 'nt' else ''), '--no-daemon', '--console=plain', '--max-workers=%s' % E('PB_JOBS', '3'), '-p', HERE, '--project-cache-dir', OUT + '/gradle-cache',
             '-PpbOut=' + OUT, '-PpbSdl=' + SDL, '-PpbNdk=' + NDK, '-PpbAbi=' + abi, '-PpbKey=' + key, '-PpbVersion=' + version(), '-PpbCode=%d' % code] + (['-PpbId=' + E('PB_APP_ID')] if E('PB_APP_ID') else []) + ['assembleDebug'],
            fresh('%s/logs/gradle_%s.log' % (OUT, abi)), env)
        found = glob.glob(made + '/*.apk')
        if len(found) != 1: sys.exit('no APK: ' + repr(found))
        bad = check_apk(found[0], abi)
        if bad:
            os.remove(found[0])
            sys.exit('THE APK IS REFUSED AND DELETED:\n  ' + '\n  '.join(bad))
        run([JAVA + '/bin/java', '-jar', SDK + '/build-tools/34.0.0/lib/apksigner.jar', 'verify', '--print-certs', found[0]], fresh('%s/logs/sign_%s.log' % (OUT, abi)))
        shutil.copyfile(found[0], to)
        print('%s  version %s (%d)  %d bytes  SHA-256 %s' % (to, version(), code, os.path.getsize(to), hashlib.sha256(open(to, 'rb').read()).hexdigest()), flush=True)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('what', choices=['deps', 'native', 'apk', 'all'])
    p.add_argument('--abi', action='append', choices=ABIS)
    p.add_argument('--jobs', type=int, default=3)
    p.add_argument('--target', action='append', default=[])
    o = p.parse_args()
    abis = o.abi or ABIS
    for abi in abis:
        if o.what in ('deps', 'all'): deps(abi, o.jobs)
        if o.what in ('native', 'all'): native(abi, o.jobs, o.target)
    if o.what in ('apk', 'all'): apk(abis)
