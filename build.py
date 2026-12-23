#!/usr/bin/env python3
"""Usage: build.py {recompiler|linux|windows|all} [--rom FILE] [--jobs N] [--profile quick|review|release]"""
import argparse, hashlib, os, shutil, subprocess, sys, tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent
BUILD = ROOT / 'build'
HOST = BUILD / 'host-tools'
TOOLS = BUILD / 'toolchain'
RECOMPILER = HOST / 'gba_recompile'
SHA1 = '3aa4d46cbbf152e440942acd5f5d37ddc7b05e1d'
MINGW = ('https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-ubuntu-22.04-x86_64.tar.xz',
         '7f4e94c4c3a22644d55d161c15c3c0cb4aae2373a83af87e460bb8c0af7058be')
SDL2 = ('https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.tar.gz',
        '83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2')
ZLIB = ('https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz',
        '9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23')
UNUSED_TARGETS = ('armv7', 'i686', 'aarch64')


def run(*argv, env=None):
    print('+', *argv, flush=True)
    subprocess.run([str(a) for a in argv], check=True, env=env)


def fetch(spec):
    url, digest = spec
    archive = TOOLS / url.rsplit('/', 1)[1]
    out = TOOLS / archive.name.split('.tar')[0]
    if not out.exists():
        TOOLS.mkdir(parents=True, exist_ok=True)
        run('curl', '-fL', '--retry', 5, '-C', '-', '-o', archive, url)
        if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
            sys.exit(f'Wrong SHA-256: {archive}')
        partial = out.with_name(out.name + '.tmp')
        with tarfile.open(archive) as t:
            t.extractall(partial, filter='data')
        next(partial.iterdir()).rename(out)
        partial.rmdir()
        archive.unlink()
    return out


def patch_engine():
    for module in ('gbarecomp', 'recomp-ui'):
        git = ['git', '-C', ROOT / module, 'apply']
        for p in sorted((ROOT / 'patches').glob(f'{module}-*.patch')):
            if subprocess.run([*git, '--reverse', '--check', p], stderr=subprocess.DEVNULL).returncode:
                run(*git, p)


def zlib(env, sdl):
    if not (sdl / 'lib/libz.a').exists():
        src, out = fetch(ZLIB), BUILD / 'zlib-windows'
        run('cmake', '-S', src, '-B', out, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
            f'-DCMAKE_TOOLCHAIN_FILE={ROOT / "cmake/windows.cmake"}', '-DZLIB_BUILD_EXAMPLES=OFF', env=env)
        run('cmake', '--build', out, '--target', 'zlibstatic', env=env)
        shutil.copy(next(out.glob('libz*.a')), sdl / 'lib/libz.a')
        for h in (src / 'zlib.h', out / 'zconf.h'):
            shutil.copy(h, sdl / 'include')


def recompiler(a):
    run('cmake', '-S', ROOT / 'gbarecomp', '-B', HOST, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
        '-DGBARECOMP_BUILD_ORACLE=OFF')
    run('cmake', '--build', HOST, '--target', 'gba_recompile', '--parallel', a.jobs)


def game(a, target):
    env, extra = dict(os.environ), []
    if target == 'windows':
        mingw = fetch(MINGW)
        for arch in UNUSED_TARGETS:
            shutil.rmtree(mingw / f'{arch}-w64-mingw32', ignore_errors=True)
        env['MFOMT_LLVM_MINGW'] = str(mingw)
        env['MFOMT_SDL2'] = str(fetch(SDL2) / 'x86_64-w64-mingw32')
        zlib(env, Path(env['MFOMT_SDL2']))
        extra = [f'-DCMAKE_TOOLCHAIN_FILE={ROOT / "cmake/windows.cmake"}', '-DGBARECOMP_STATIC_RELEASE=ON',
                 f'-DGBARECOMP_MINGW_PREFIX_UNIX={env["MFOMT_SDL2"]}', '-DCMAKE_EXE_LINKER_FLAGS=-static']
    out = BUILD / target
    run('cmake', '-S', ROOT, '-B', out, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
        f'-DGBARECOMP_ROM={a.rom.resolve()}', f'-DGBARECOMP_RECOMPILER={RECOMPILER}',
        f'-DGBARECOMP_BUILD_PROFILE={a.profile}', f'-DGBARECOMP_BUILD_JOBS={a.jobs}', *extra, env=env)
    run('cmake', '--build', out, '--target', 'MFoMTRecomp', '--parallel', a.jobs, env=env)



def check_dlls(exe):
    objdump = shutil.which('objdump')
    if objdump and 'SDL2.dll' in subprocess.run([objdump, '-p', exe], capture_output=True, text=True).stdout:
        sys.exit(f'{exe} depends on SDL2.dll, which is not packaged')


def package(a, target):
    src, out = BUILD / target, ROOT / 'dist' / target
    exe = 'MFoMTRecomp.exe' if target == 'windows' else 'MFoMTRecomp'
    if target == 'windows':
        check_dlls(src / exe)
    out.mkdir(parents=True, exist_ok=True)

    def link(s, d):
        d = Path(d)
        d.parent.mkdir(parents=True, exist_ok=True)
        d.unlink(missing_ok=True)
        try:
            os.link(s, d)
        except OSError:
            shutil.copy2(s, d)

    for f in (src / exe, src / 'game.toml', ROOT / 'LEIA-ME.txt'):
        link(f, out / f.name)
    for d in ('assets', 'third-party'):
        shutil.copytree(src / d, out / d, dirs_exist_ok=True)
    shutil.copytree(ROOT / 'mods/preloaded/packages', out / 'mods/packages', dirs_exist_ok=True)
    for module in ('gbarecomp', 'recomp-ui'):
        for f in ('LICENSE', 'PERMISSIONS.md'):
            if (ROOT / module / f).is_file():
                link(ROOT / module / f, out / 'licencas' / f'{module}-{f}')
    link(a.rom, out / 'rom/mfomt_us.gba')
    if (ROOT / 'graficos/retratos.hd').is_file():
        link(ROOT / 'graficos/retratos.hd', out / 'graficos/retratos.hd')


p = argparse.ArgumentParser(description=__doc__)
p.add_argument('target', choices=('recompiler', 'linux', 'windows', 'all'))
p.add_argument('--rom', type=Path, default=ROOT / 'rom/mfomt_us.gba')
p.add_argument('--jobs', type=int, default=2)
p.add_argument('--profile', choices=('quick', 'review', 'release'), default='quick')
a = p.parse_args()
if not a.rom.is_file() or hashlib.sha1(a.rom.read_bytes()).hexdigest() != SHA1:
    sys.exit(f'ROM missing or different from the original US one: {a.rom}')
(BUILD / 'tmp').mkdir(parents=True, exist_ok=True)
os.environ['TMPDIR'] = str(BUILD / 'tmp')
patch_engine()
recompiler(a)
for t in ('linux', 'windows'):
    if a.target in (t, 'all'):
        game(a, t)
        package(a, t)
