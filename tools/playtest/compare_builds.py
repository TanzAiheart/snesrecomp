#!/usr/bin/env python3
"""Run two builds of a port with the same save and buttons, and compare every
captured frame. With no graphics change between them, any difference is a bug.

    compare_builds.py --a old/Game --b new/Game --rom game.sfc --out out/ \\
        --run save1.srm:in1.txt --run save2.srm:in2.txt --frames 5000

The same build can be both, with an environment of its own on one side
(README.md): --b-env SNESRECOMP_AOT_RESUME=0. Prints one line per run and
exits 1 on a difference, a missing frame, a crash or a timeout.
"""
import argparse, concurrent.futures as cf, os, shutil, subprocess, sys, time


def play(exe, rom, srm, script, out, a, env):
    for d in ('png', os.path.dirname(a.save_name) or '.'):
        os.makedirs(os.path.join(out, d), exist_ok=True)
    game = os.path.join(out, 'game')
    shutil.copy(exe, game)                      # saves live next to the program
    if srm != '-':
        shutil.copy(srm, os.path.join(out, a.save_name))
    with open(os.path.join(out, 'config.ini'), 'w') as f:
        f.write('[General]\nDisableFrameDelay = 1\n')
    e = dict(os.environ, SDL_AUDIODRIVER='dummy', SDL_AUDIO_DRIVER='dummy', SNESRECOMP_LOG_CONSOLE='1')
    if a.watch:
        e['SNESRECOMP_RAM_WATCH'] = a.watch
    e.update(kv.split('=', 1) for kv in env)
    cmd = ['./game', '--no-launcher', '--input-script', script, '--capture-out', 'png',
           '--capture-size', a.size, '--capture-every', str(a.every), '--exit-at-frame', str(a.frames), rom]
    if shutil.which('xvfb-run') and not os.environ.get('DISPLAY'):
        cmd = ['xvfb-run', '-a'] + cmd
    t = time.time()
    with open(os.path.join(out, 'log.txt'), 'w') as log:
        try:
            code = subprocess.run(cmd, cwd=out, env=e, stdout=log, stderr=log, timeout=a.timeout).returncode
        except subprocess.TimeoutExpired:
            code = 'timeout'
    os.remove(game)
    return code, time.time() - t


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--a', required=True, help='the build to trust')
    p.add_argument('--b', required=True, help='the build to check')
    p.add_argument('--rom', required=True)
    p.add_argument('--out', required=True, help='a new folder')
    p.add_argument('--run', action='append', required=True, metavar='SAVE:INPUT', help='- for no save')
    p.add_argument('--frames', type=int, default=5000)
    p.add_argument('--every', type=int, default=25)
    p.add_argument('--size', default='256x224')
    p.add_argument('--a-env', action='append', default=[], metavar='K=V')
    p.add_argument('--b-env', action='append', default=[], metavar='K=V')
    p.add_argument('--watch', help='work RAM bytes to log, e.g. 000B,12FB')
    p.add_argument('--save-name', default='saves/save.srm', help="the host's sram_path")
    p.add_argument('--timeout', type=int, default=600, help='seconds per game')
    p.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2), help='pairs at once')
    a = p.parse_args()
    out = os.path.abspath(a.out)
    if os.path.exists(out):
        sys.exit(f'{out} exists; name a new folder')
    rom = os.path.abspath(a.rom)

    def pair(n, spec):
        srm, script = (x if x == '-' else os.path.abspath(x) for x in spec.rsplit(':', 1))
        dirs = [os.path.join(out, f'{n:02d}', s) for s in 'ab']
        with cf.ThreadPoolExecutor(2) as two:
            r = list(two.map(lambda t: play(os.path.abspath(t[0]), rom, srm, script, t[1], a, t[2]),
                             ((a.a, dirs[0], a.a_env), (a.b, dirs[1], a.b_env))))
        shots = [{f: open(os.path.join(d, 'png', f), 'rb').read() for f in os.listdir(os.path.join(d, 'png'))} for d in dirs]
        names = sorted(shots[0].keys() | shots[1].keys())
        bad = [f for f in names if shots[0].get(f) != shots[1].get(f)]
        ok = bool(names) and not bad and r[0][0] == 0 and r[1][0] == 0
        print(f"{'ok  ' if ok else 'FAIL'} {n:02d} {os.path.basename(srm)}: {len(names) - len(bad)} of {len(names)} frames the same"
              f"{', first ' + bad[0] if bad else ''}; exit {r[0][0]}/{r[1][0]}; {r[0][1]:.1f} s / {r[1][1]:.1f} s", flush=True)
        return ok

    with cf.ThreadPoolExecutor(a.jobs) as pool:
        results = list(pool.map(lambda t: pair(*t), enumerate(a.run, 1)))
    print(f'{sum(results)} of {len(results)} runs identical')
    sys.exit(0 if all(results) else 1)


if __name__ == '__main__':
    main()
