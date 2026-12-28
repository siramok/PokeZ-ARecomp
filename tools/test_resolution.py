"""F1 > Resolution and Render scale (runtime/settings.c, runtime/nvn/output_scale.c): the sizes listed for what a display
reports, how the two are saved (and what v0.1.34 reads), and that every value of an older file is drawn as before, but for
3x and 4x on small displays. No game files or player settings are used."""
import itertools
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DESKTOP = (1280, 800), [(1280, 800), (1280, 720), (1024, 768), (864, 486), (800, 600), (720, 480), (640, 480)]
UPRIGHT = DESKTOP[0], DESKTOP[1] + [(h, w) for w, h in DESKTOP[1]]  # (X11 reports those too)
GAMESCOPE = (3840, 2160), [(3200, 1800), (2880, 1800), (2560, 1600), (2560, 1440), (1920, 1200), (1920, 1080), (1680, 1050),
                           (1600, 1200), (1600, 900), (1440, 900), (1280, 1024), (1280, 800), (1280, 720), (1024, 768),
                           (800, 600), (640, 480), (320, 200), (3840, 2160), (1920, 1080)]
AUTO, A169, A43, A219 = 0, 1, 2, 4


def display(d):
    return f'display {d[0][0]} {d[0][1]} ' + ' '.join(f'{w}x{h}' for w, h in d[1])


def size(mode, lines_one=1080):  # the N of an older file's N x
    return {'1x': 1, '1.5x': 1.5, '2x': 2, '3x': 3, '4x': 4}[mode] * lines_one


with tempfile.TemporaryDirectory() as directory:
    directory = Path(directory)
    exe = directory / ('resolution.exe' if os.name == 'nt' else 'resolution')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-Iruntime', *(['-I' + os.environ['DEPS'] + '/include'] if os.environ.get('DEPS') else []),
                    'runtime/settings.c', 'runtime/cosmetic_colour.c', 'runtime/nvn/output_scale.c',
                    'tools/test_resolution.c', '-o', str(exe), '-lm'], cwd=ROOT, check=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith('LARECOMP_')}
    env.update(LARECOMP_STEAM_DECK='0', LARECOMP_DYN_TEST='1')
    ini = directory / 'test.ini'
    count = 0

    def run(text, *commands):
        ini.write_text(text)
        out = subprocess.run([str(exe), 'run'], input=''.join(c + '\n' for c in commands), capture_output=True, text=True,
                             check=True, env=dict(env, LARECOMP_SETTINGS=str(ini))).stdout.splitlines()
        return [line for line in out if not line.startswith('[')]

    def saved():
        return dict(line.split(' = ', 1) for line in ini.read_text().splitlines() if ' = ' in line)

    def drawn(line):  # (the finished picture)
        return tuple(int(v) for v in line.split()[:2])

    # older values: (display, shape) x (resolution, output_resolution) x upscaling, against what was drawn before
    cases, expect = [], []
    shapes = {AUTO: None, A43: 4 / 3, A169: 16 / 9, A219: 64 / 27}
    for (dw, dh), aspect, res, out, up, hand, igpu in itertools.product(
            [(1280, 800), (1920, 1080), (2560, 1440), (3440, 1440), (3840, 2160)], shapes,
            ['match', 'dynamic', '75%', '50%', '25%', '1x', '1.5x', '2x', '3x', '4x'], ['match', '1x', '1.5x', '2x', '3x', '4x'],
            [100, 67, 33], [0, 1], [0, 1]):
        w, h = dw, dh
        a = shapes[aspect]
        if a and abs(dw / dh / a - 1) > .02:
            w, h = min(dw, dh * a), min(dw, dh * a) / a
        upscaling = up < 100
        mode = out if upscaling else res
        if mode in ('match', 'dynamic', '75%', '50%', '25%'):
            lines = h * {'75%': .75, '50%': .5, '25%': .25}.get(mode, 1)
        else:
            lines = size(mode, 720 if hand or (mode == '1x' and igpu and not upscaling) else 1080)
            if mode in ('3x', '4x') and not upscaling:
                lines = min(lines, 2 * h)  # (the one change)
        cases.append(f'{dw} {dh} {aspect} {res} {out} {up} {int(upscaling)} {hand} {igpu}')
        expect.append((lines * w / h, lines))
    got = subprocess.run([str(exe), 'table'], input=''.join(c + '\n' for c in cases), capture_output=True, text=True,
                         check=True, env=env).stdout.splitlines()
    assert len(got) == len(cases)
    for case, want, line in zip(cases, expect, got):
        w, h = drawn(line)
        assert abs(w - want[0]) <= 1.5 and abs(h - want[1]) <= 1.5, (case, want, line)
    count += len(cases)

    # the sizes listed for what a display reports: Native first, then smaller ones of the shape
    for d, aspect, want in [
            (DESKTOP, AUTO, '1280x800'), (UPRIGHT, AUTO, '1280x800'), (DESKTOP, A169, '1280x720 864x486'),
            (UPRIGHT, A43, '1067x800 1024x768 800x600 640x480'),
            (GAMESCOPE, AUTO, '3840x2160 3200x1800 2560x1440 1920x1080'),  # (once each; nothing under half the height)
            (GAMESCOPE, A43, '2880x2160 1600x1200'), (GAMESCOPE, A219, '3840x1620'),
            (((1920, 1080), []), AUTO, '1920x1080')]:  # (a display that reports nothing)
        assert run('', display(d), f'aspect {aspect}', 'sizes') == [want], (d, aspect, want)
        count += 1

    # a smaller Resolution and a Render scale: saved, read back, and a word v0.1.34 knows for the nearest picture
    tv = (3840, 2160), [(2560, 1440), (1920, 1080), (1280, 720)]
    for res, scale, word, line, picture in [
            ('1920 1080', 100, '50%', '1920x1080 100', (1920, 1080)), ('1920 1080', 200, 'match', '1920x1080 200', (3840, 2160)),
            ('0 0', 150, '3x', 'native 150', (5760, 3240)), ('0 0', 60, '50%', 'native 60', (2304, 1296)),
            ('2560 1440', 75, '50%', '2560x1440 75', (1920, 1080))]:
        got = run('volume = 1\n', display(tv), f'res {res}', f'scale {scale}', 'draw', 'save')
        s = saved()
        assert drawn(got[0]) == picture and s['resolution'] == word and s['render'] == f'{line} {word}', (res, scale, got, s)
        text = ini.read_text()
        assert drawn(run(text, display(tv), 'draw', 'save')[0]) == picture and ini.read_text() == text, (res, scale)
        # changed by hand, by a script or by v0.1.34 (which drops the other line): that word counts
        assert drawn(run(text.replace(f'resolution = {word}\n', 'resolution = 25%\n'), display(tv), 'draw')[0]) == (960, 540)
        count += 1
    # what older versions can say alone stays as it was, without the new line
    for word in ['auto', 'match', '75%', '50%', '25%', 'dynamic', '1x', '1.5x', '2x', '3x', '4x']:
        run(f'resolution = {word}\n', display(tv), 'save')
        assert saved()['resolution'] == word and 'render' not in saved(), (word, saved())
        count += 1

    # while running: another display and another shape. Native for now, the choice stays saved
    deck_screen = DESKTOP
    got = run('volume = 1\n', display(tv), 'res 1920 1080', 'scale 100', 'draw', display(deck_screen), 'draw', 'save',
              display(tv), 'draw', f'aspect {A43}', 'draw', f'aspect {AUTO}', 'draw')
    assert [drawn(x) for x in got] == [(1920, 1080), (1280, 800), (1920, 1080), (2880, 2160), (1920, 1080)], got
    assert saved()['render'].startswith('1920x1080 '), saved()
    # an older file's 2x docked and undocked: the same picture on both, as before
    got = run('resolution = 2x\n', display(tv), 'draw', display(deck_screen), 'draw')
    assert [drawn(x)[1] for x in got] == [2160, 2160], got
    count += 2

    # the recommendation and the Steam Deck preset take Resolution back to Native
    start = 'resolution = 50%\nrender = 1920x1080 100 50%\n'
    got = run(start, display(tv), 'draw', 'recommend', 'draw', 'save')
    assert drawn(got[0]) == (1920, 1080) and drawn(got[1])[1] != 0 and 'render' not in saved(), (got, saved())
    run(start, display(tv), 'deck', 'save')
    assert saved()['render'] == '1920x1080 100 50%', saved()  # (put back as the preset's row moves on)
    count += 2
    print(f'{count} resolution cases passed')
