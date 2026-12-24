"""Runs the game without a window, in its own folder, and returns frames, state and timings."""
import os, re, shutil, struct, subprocess, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASE = ROOT / 'build/testes'  # save states come from the ROM, so they stay out of git
EXE = ROOT / 'build/linux/MFoMTRecomp'
MODES = ('off', 'light', 'diorama')


def probe():
    source, lib = ROOT / 'tests/probe.c', BASE / 'probe.so'
    if not lib.exists() or lib.stat().st_mtime < source.stat().st_mtime:
        subprocess.run(['gcc', '-shared', '-fPIC', '-O1', '-o', lib, source, '-ldl'], check=True)
    return lib


def play(state, frames, mode=0, smooth=1, keys='', script='', shots=(), warp=None, size='960x540', dump=None,
         uncapped=True, width=288, exe=EXE, timeout=90, env=None, motion=0):
    """script: 'frame BUTTON' lines. shots: evenly spaced frames to capture. keys: see probe.c."""
    folder = Path(tempfile.mkdtemp(prefix='r', dir=BASE))
    try:
        for n in ('assets', 'third-party', 'game.toml'):
            (folder / n).symlink_to(ROOT / 'dist/linux' / n)
        for n in ('mods', 'rom', 'shots', 'recomp_cache'):
            (folder / n).mkdir()
        (folder / 'mods/packages').symlink_to(ROOT / 'mods/preloaded/packages')
        (folder / 'rom/mfomt_us.gba').symlink_to(ROOT / 'rom/mfomt_us.gba')
        (folder / 'graficos').symlink_to(ROOT / 'graficos')
        os.link(exe, folder / 'MFoMTRecomp')
        (folder / 'controles.ini').write_text(
            f'img.filter = {smooth}\nimg.hd2d = {mode}\nimg.portraits = 1\nctl.icons = 0\nctl.mouse = 0\n')
        if motion:
            (folder / 'mods/state.toml').write_text(
                'format_version = 1\n[[package]]\nid = "gbarecomp.feature.motion"\nversion = "1.0.0"\n[[feature]]\n'
                'package_id = "gbarecomp.feature.motion"\nid = "frame-rate"\nenabled = true\n'
                f'[feature.values]\nrate = "{motion}"\n')
        args = ['./MFoMTRecomp', '--no-launcher', '--window', '--load-state', BASE / state, '--view-width', width,
                '--no-resize-view', '--sharp-filter', 0, '--linear-filter', 1, '--frames', frames]
        if uncapped:
            args.append('--uncapped')
        if script:
            (folder / 'script.txt').write_text(script)
            args += ['--input-script', 'script.txt']
        if shots:
            step = shots[1] - shots[0] if len(shots) > 1 else frames
            args += ['--capture-size', size, '--capture-from', shots[0], '--capture-to', shots[-1],
                     '--capture-every', step, '--capture-out', folder / 'shots']
        if dump:
            args += ['--dump-state', BASE / dump]
        env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy', HOME=str(folder), **(env or {}))
        if keys:
            env.update(LD_PRELOAD=str(probe()), PROBE_KEYS=keys, PROBE_OUT=str(folder / 'screen'))
        if warp:
            env['MFOMT_WARP'] = '%d,%d,%d' % tuple(warp)
        r = subprocess.run([str(a) for a in args], cwd=folder, env=env, capture_output=True, text=True,
                           errors='replace', timeout=timeout)
        log = r.stdout + r.stderr
        number = lambda name: float((re.search(rf'\b{name}=([0-9.]+)', log) or [0, -1])[1])
        from PIL import Image
        images = [Image.open(f).convert('RGB').copy() for f in sorted((folder / 'shots').iterdir())
                  if f.suffix in ('.png', '.ppm', '.bmp')]
        return dict(rc=r.returncode, log=log, shots=images, ms=number('frame_ms'), late=number('late_frames'),
                    ini=(folder / 'controles.ini').read_text())
    finally:
        shutil.rmtree(folder)


class Memory:
    """EWRAM and IWRAM of a save state."""

    def __init__(self, name):
        self.b = bytearray((BASE / name).read_bytes())

    def _at(self, a):
        return a - 0x2000000 + 0x108 if a < 0x3000000 else a - 0x3000000 + 0x40108

    def u32(self, a):
        return struct.unpack_from('<I', self.b, self._at(a))[0] if 0x2000000 <= a < 0x3008000 else 0

    def world(self):
        scene = self.u32(self.u32(0x0300040C) + 0x35C)
        o = self.u32(self.u32(scene + 4) + 0xA8)
        return o if self.u32(o) == 0x080EE404 else 0

    def map(self):
        """(map id, graphics id)"""
        m = self.u32(self.world() + 4)
        return self.u32(m), self.u32(m + 4)

    def set_clock(self, season=None, hour=None):
        a = self.u32(self.world() + 0x1038) + 0x10
        v = self.u32(a)
        if season is not None:
            v = v & ~0x300 | season << 8
        if hour is not None:
            v = v & ~0x07FF0000 | hour << 16
        struct.pack_into('<I', self.b, self._at(a), v)

    def ram(self):
        return bytes(self.b[0x108:0x48108])

    def save(self, name):
        (BASE / name).write_bytes(self.b)
