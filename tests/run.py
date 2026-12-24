#!/usr/bin/env python3
"""Regression checks. Exits with 1 if anything breaks.

  run.py [off text memory state speed motion session maps] [--reference EXE] [--maps A-B]

Needs the Linux build, your ROM and three save states in build/testes/: saida.state (farm,
holding Up reaches the north exit within 30 frames), fazenda.state (free on the farm) and
conversa.state (a dialogue is open). `off` compares with an older executable (--reference).
"""
import argparse, re, sys, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.dont_write_bytecode = True
from harness import BASE, EXE, MODES, Memory, play

WALK = ''.join(f'{20 + 60 * i} {k}\n' for i, k in enumerate(('UP', 'RIGHT', 'DOWN', 'LEFT', 'A', 'RIGHT', 'B', 'UP')))
failures = 0


def check(name, ok, detail=''):
    global failures
    failures += not ok
    print('ok  ' if ok else 'FAIL', name, detail, flush=True)


def memory_after(state, frames, name, **options):
    r = play(state, frames, dump=name, **options)
    try:
        return Memory(name) if r['rc'] == 0 else None
    finally:
        (BASE / name).unlink(missing_ok=True)


def off(a):
    if not a.reference:
        return print('skip off: no --reference')
    for state in ('fazenda.state', 'conversa.state', 'casa.state'):
        new, old = (play(state, 90, script=WALK, shots=(30, 60, 89), exe=e)['shots'] for e in (EXE, a.reference))
        same = len(new) == len(old) >= 2 and all(x.tobytes() == y.tobytes() for x, y in zip(new, old))
        check(f'HD-2D off draws the same as before: {state}', same, f'{len(new)} frames')


def text(a):
    box = [play('conversa.state', 60, m, shots=(58,))['shots'][-1].crop((90, 350, 870, 530)).tobytes() for m in range(3)]
    check('dialogue box is identical in the three modes', box[0] == box[1] == box[2])


def memory(a):
    ram = [memory_after('fazenda.state', 600, f'm{m}.state', mode=m, script=WALK) for m in range(3)]
    check('game memory is identical in the three modes', all(ram) and len({r.ram() for r in ram}) == 1)


def state(a):
    straight = memory_after('fazenda.state', 400, 's0.state', mode=2)
    try:
        play('fazenda.state', 200, 2, dump='s1.state')
        resumed = memory_after('s1.state', 201, 's2.state', mode=2)  # loading takes one frame
    finally:
        (BASE / 's1.state').unlink(missing_ok=True)
    check('saving and loading does not change the game', straight and resumed and straight.ram() == resumed.ram())


def speed(a):
    for m in range(3):
        r = play('fazenda.state', 600, m, uncapped=False)  # without a script the game paces itself
        check(f'60 steps per second, {MODES[m]}', r['rc'] == 0 and 0 <= r['late'] <= 20, f"{r['late']:.0f} late frames of 600")


def motion(a):
    import numpy as np

    def scroll(one, two):
        one, two = (np.asarray(i).astype(int)[100:200, 20:400].sum(2) for i in (one, two))
        return min(range(-12, 13), key=lambda d: abs(one[:, 20:-20] - two[:, 20 + d:360 + d]).mean())

    for m, smooth in ((0, 0), (0, 1), (1, 1), (2, 1)):
        name = f"{MODES[m]}, {'smooth' if smooth else 'original'} pixels"
        shots = play('fazenda.state', 60, m, smooth=smooth, script='10 RIGHT\n', motion=144, shots=tuple(range(40, 64)),
                     uncapped=False)['shots']
        steps = [scroll(*pair) for pair in zip(shots, shots[1:])]
        check(f'144 Hz, {name}: every picture is new', len(shots) == 24 and len({i.tobytes() for i in shots}) == 24)
        check(f'144 Hz, {name}: even scroll', bool(steps) and max(steps) - min(steps) <= 1 and steps[0], f'{steps}')
        rate = []
        for frames in (120, 480):
            began = time.time()
            r = play('fazenda.state', frames, m, smooth=smooth, motion=144, uncapped=False)
            rate.append((time.time() - began, int((re.search(r'interpolated samples=(\d+)', r['log']) or (0, 0))[1])))
        shown = (rate[1][1] - rate[0][1]) / (rate[1][0] - rate[0][0])
        check(f'144 Hz, {name}: pictures per second', shown >= 130, f'{shown:.0f}')


def session(a):
    script = ''.join(f'{30 + 45 * i} {("UP", "RIGHT", "DOWN", "LEFT", "A", "B", "START", "B")[i * i * 7 % 8]}\n' for i in range(400))
    r = play('fazenda.state', 18000, 2, script=script, timeout=500)
    check('long session, 18000 frames (5 minutes of play)', r['rc'] == 0, f"{r['ms']:.1f} ms per frame")


def maps(a):
    first, last = map(int, a.maps.split('-'))

    def visit(m):
        name = f'v{m}.state'
        try:
            r = play('saida.state', 170, 2, script='1 UP\n40 -\n', warp=(m, 120, 120), dump=name, shots=(165,))
            lit = max(hi for _, hi in r['shots'][-1].crop((0, 0, 960, 440)).getextrema()) if r['shots'] else 0
            return m, r['rc'] == 0 and lit > 60 and Memory(name).map()[0] == m
        finally:
            (BASE / name).unlink(missing_ok=True)

    with ThreadPoolExecutor(5) as pool:
        bad = [m for m, ok in pool.map(visit, range(first, last + 1)) if not ok]
    check(f'maps {first} to {last} load in diorama mode', not bad, f'broken: {bad}' if bad else '')


CHECKS = dict(off=off, text=text, memory=memory, state=state, speed=speed, motion=motion, session=session, maps=maps)
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument('checks', nargs='*', metavar='check', help=' '.join(CHECKS))
p.add_argument('--reference', type=Path)
p.add_argument('--maps', default='0-71')
a = p.parse_args()
for name in a.checks or CHECKS:
    CHECKS[name](a)
sys.exit(failures > 0)
