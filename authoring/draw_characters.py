"""Draw the ten characters' line art and the shared face into panel_templates.json.

The figures are built from straight edges, circles and arcs. Coordinates share
the face's origin: the head is a circle of radius 11 centred on (0, -15), the
collar sits at y = 1 and every figure stands on y = 29.
"""
from pathlib import Path
import json
import math
import re

ROOT = Path(__file__).resolve().parents[1]


def poly(*points, closed=False):
    """One subpath of straight edges."""
    out = []
    for x, y in points:
        text = f'{round(x, 1) + 0:g} {round(y, 1) + 0:g}'
        if not out or out[-1] != text:
            out.append(text)
    if closed and out[0] == out[-1]:
        out.pop()
    return 'M' + 'L'.join(out) + ('Z' if closed else '')


def mirror(points):
    return [(-x, y) for x, y in points]


def pair(*points, closed=False):
    """The same subpath on both sides."""
    return [poly(*points, closed=closed), poly(*mirror(points), closed=closed)]


def symmetric(*half, closed=True):
    """A left half from top to bottom, joined to its reflection."""
    return poly(*half, *[p for p in reversed(mirror(half)) if p[0] != 0], closed=closed)


def arc(x, y, radius, start, end, steps):
    """Points along a circle, in degrees clockwise from the right."""
    return [(x + radius * math.cos(math.radians(start + (end - start) * i / steps)),
             y + radius * math.sin(math.radians(start + (end - start) * i / steps))) for i in range(steps + 1)]


def ring(x, y, radius, sides):
    return poly(*arc(x, y, radius, 0, 360, sides)[:-1], closed=True)


TEMPLE = (-10.6, -17.8)
JAW = arc(0, -15, 11, 195, -15, 18)
NECK = pair((-3.6, -4.6), (-3.6, 1))
EARS = pair((-10.8, -17), (-13, -16.4), (-12.8, -13), (-10.8, -12.6))
ARMS = pair((-14.4, 12.8), (-14.4, 18.6), (-12.9, 20.2), (-11.4, 18.6), (-11.4, 14.4))


def shoes(x=5.6, width=3.4):
    return pair((-x - width, 29), (-x - width, 27.4), (-x - width + 1.6, 26.2), (-x + width - 1.6, 26.2),
                (-x + width - .4, 29), closed=True)


def trousers(x, top, crotch):
    """One outline from hip to hip, so the black fill under it covers both legs."""
    return symmetric((-x, top), (-x, 26), (-1.6, 26), (0, crotch), closed=False)


def sawtooth(teeth, left, right, base, tip):
    """Short even points along a flat top."""
    step = (right - left) / teeth
    out = [(left, base)]
    for i in range(teeth):
        out += [(left + step * (i + .5), tip), (left + step * (i + 1), base)]
    return out


def characters():
    tee = symmetric((-2, 3.6), (-3.6, 1), (-9.4, 2.8), (-16, 12), (-11.4, 14.8), (-10, 12.6), (-10, 21.6))
    return [
        # 0, voice 2: short sawtooth flat-top growing straight from the head, T-shirt, shorts.
        [*NECK, *EARS,
         poly(TEMPLE, *sawtooth(4, -10.6, 10.6, -27.4, -32.6), (10.6, -17.8)),
         tee, *ARMS, trousers(10, 21.6, 23.4), *shoes()],
        # 1, voice 5: long hair swept from an off-centre part, V-neck A-line dress.
        [*NECK,
         poly((-14.6, 5), (-14.6, -20), (-10.4, -28), (-3.4, -31.4), (3.4, -31.4), (10.4, -28), (14.6, -20), (14.6, 5),
              (11.2, 5), (11.2, -18), (-4, -26.4), (-11.2, -18), (-11.2, 5), closed=True),
         symmetric((0, 7.4), (-3.6, 1), (-8, 2.8), (-6.4, 13.4), (-15.4, 27)),
         poly((-6.4, 13.4), (6.4, 13.4)),
         *pair((-8, 2.8), (-11.2, 5), (-13.6, 16.4), (-12.4, 18.4), (-10.6, 17.2), (-7.2, 8.4)),
         *pair((-5.2, 27), (-5.2, 29), (-2, 29), (-2, 27))],
        # 2, voice 6: fringe swept to a flick, T-shirt.
        [*NECK, *EARS,
         poly(TEMPLE, (-12.8, -22), (-11, -28), (-3.6, -32.4), (6.4, -31.4), (12, -26), (13.8, -20), (7.4, -21.6),
              (3.4, -26), (-4, -22), (-9.4, -21.6), closed=True),
         poly((10.6, -17.8), (9.7, -21)),
         tee, *ARMS, trousers(9.6, 21.6, 23.4), *shoes()],
        # 3, voice 9: the diva. High bun, M hairline, shawl, bell gown.
        [*NECK,
         ring(0, -34, 4.6, 12),
         poly(TEMPLE, (-13, -19), (-12, -25.4), (-5.6, -29.4), (5.6, -29.4), (12, -25.4), (13, -19), (10.6, -17.8),
              (6, -24.4), (0, -21.6), (-6, -24.4), closed=True),
         *pair((-12.4, -13.6), (-14, -11), (-12.4, -8.4), (-10.8, -11), closed=True),
         symmetric((0, 8.6), (-3.6, 1), (-9.6, -.4), (-15.4, 6), (-10, 9.6), (0, 15.6)),
         symmetric((-10, 9.6), (-19, 29), closed=False),
         *pair((-3.4, 13.6), (-7.4, 29))],
        # 4, voice 10: side part, bow tie, tailcoat.
        [*NECK, *EARS,
         poly(TEMPLE, (-12.8, -21), (-11.4, -26.4), (-6.4, -30), (-3, -34), (5.4, -34), (12, -29.6), (13.6, -22),
              (10.6, -17.8), (9, -21.4), (-5.4, -25), (-9, -21.4), closed=True),
         poly((-6.4, -30), (-5.4, -25)),
         symmetric((0, 16), (-5.4, 8.4), (-8, 7.4), (-3.6, 1), (-12.4, 3), (-17.6, 18.6), (-15.6, 20.6), (-13.4, 19.6),
                   (-14.4, 26), (-3, 26), (0, 21)),
         poly((0, 16), (0, 21)),
         *pair((-12, 11), (-13.4, 19.6)),
         *pair((0, 3.6), (-4.8, 1), (-4.8, 6.2), closed=True),
         *shoes(5, 3.4)],
        # 5, voice 1: pigtails, headband, collared dress.
        [*NECK,
         poly(TEMPLE, (-11.8, -22), (-8.4, -28), (-3.4, -30.4), (3.4, -30.4), (8.4, -28), (11.8, -22), (10.6, -17.8),
              (7, -21.8), (-7, -21.8), closed=True),
         poly((-11.2, -23.4), (-6.6, -26), (6.6, -26), (11.2, -23.4)),
         *pair((-12, -22.4), (-17.4, -27), (-20.6, -20), (-17.4, -11.4), closed=True),
         symmetric((-3.6, 1), (-8, 2.6), (-13, 8), (-9.6, 11.4), (-7.4, 9.6), (-7.4, 13), (-14.4, 24.4)),
         *pair((0, 2.4), (-3, 6.4), (-6.8, 2.2)),
         *pair((-12, 9.2), (-13.6, 15), (-12.4, 16.8), (-10.6, 16), (-9.6, 11.4)),
         *pair((-5.6, 24.4), (-5.6, 26.2)),
         *shoes(5.6, 3)],
        # 6, voice 7: beanie with a puff ball, round glasses, pocketed jacket.
        [*NECK,
         *pair(TEMPLE, (-9.4, -21.8)),
         poly((-11.8, -21.8), (-12.6, -26.4), (12.6, -26.4), (11.8, -21.8), closed=True),
         *[poly((x, -26.4), (x, -21.8)) for x in (-6.4, 0, 6.4)],
         poly((-11.6, -26.4), (-10.4, -31.6), (-6, -35), (3, -35), (8.6, -32.2), (11.6, -26.4)),
         ring(-11.3, -37.3, 5, 12),
         ring(-3.9, -18, 3.2, 10), ring(3.9, -18, 3.2, 10),
         symmetric((0, 7.6), (-3.6, 1), (-10, 2.8), (-16.4, 16.4), (-14.8, 18.6), (-12.4, 17.4), (-11, 13.4), (-12, 24)),
         poly((0, 7.6), (0, 24)),
         *pair((-3.6, 1), (-6.8, 5.4), (0, 7.6)),
         *pair((-9, 16), (-4, 16), (-4, 20.4), (-9, 20.4), closed=True),
         *pair((-5.6, 24), (-5.6, 26.2)),
         *shoes(5.6, 3.4)],
        # 7, voice 8: sparse tufts, broad jacket with a pointed collar.
        [*NECK, *EARS,
         poly(*arc(0, -15, 11, 195, 345, 12)),
         *[poly(*((r * math.cos(math.radians(a)), -15 + r * math.sin(math.radians(a))) for r in (11, 15.4)))
           for a in (222, 246, 270, 294, 318)],
         symmetric((0, 16.6), (-3.4, 8), (-3.6, 1), (-13, 2.8), (-20.6, 15.4), (-18.6, 18.4), (-15.8, 17.4), (-13.4, 13.2),
                   (-13.4, 24)),
         *pair((-3.6, 1), (-8.4, 10), (-3.4, 8)),
         poly((0, 16.6), (0, 24)),
         *pair((-6.6, 24), (-6.6, 26.2)),
         *shoes(6.6, 3.8)],
        # 8, voice 3: bob with a side fringe, triangle earrings, striped top, skirt.
        [*NECK,
         poly((-15.4, -10), (-14.4, -24), (-7.4, -32), (6.4, -32), (14.4, -24), (15.4, -10), (11.4, -10), (11.2, -18.6),
              (3.4, -22), (-4, -27), (-11.2, -18.6), (-11.4, -10), closed=True),
         *pair((-13.4, -8), (-16, -3), (-10.8, -3), closed=True),
         symmetric((-2, 3.4), (-3.6, 1), (-9, 2.8), (-14.8, 16.4), (-13.4, 18.6), (-11.4, 17.6), (-9.2, 12), (-8.8, 20)),
         *[poly((-x, y), (x, y)) for x, y in ((9.4, 8), (9.2, 12), (9, 16))],
         symmetric((-8.8, 20), (-13, 26.4), closed=False),
         *pair((-6, 26.4), (-6, 29), (-2.4, 29), (-2.4, 26.4))],
        # 9, voice 4: curtains parted in the middle, long scarf, jumper.
        [*pair((-3.6, -4.6), (-3.6, 0)), *pair((-12.5, -15.6), (-12.7, -13), (-10.8, -12.6)),
         symmetric((0, -30.4), (-3, -33), (-9.4, -30.6), (-13.6, -24), (-12.6, -15.6), (-9, -18), (-6, -23), (0, -27.4)),
         poly((0, -30.4), (0, -27.4)),
         symmetric((-6.6, 0), (-7.4, 4), (-5.4, 7), closed=True),
         poly((1.4, 7), (1.4, 19.6), (6.8, 19.6), (6.8, 5.2)),
         poly((1.4, 17), (6.8, 17)),
         symmetric((-5.4, 7), (-7.2, 3.2), (-10.4, 4.4), (-15.4, 16.8), (-13.8, 18.8), (-11.6, 17.8), (-10, 13), (-10, 22.4)),
         trousers(9.4, 22.4, 23.8),
         *shoes()],
    ]


def path(node, d, width):
    return f'<path id="troupe_node_{node}" d="{d}" fill="none" stroke="#cccccc" stroke-width="{width}"/>'


def _compact(markup):
    return re.sub(r' (?=[LZ][-\d"])', '', markup)


def templates(art):
    # Path text without redundant spaces keeps the artwork inside the SDK's 128 KiB.
    art = {name: [_compact(p) for p in value] if isinstance(value, list) else _compact(value)
           for name, value in art.items()}
    art['bodies'] = [path(85 + i, ''.join(parts), '1.3') for i, parts in enumerate(characters())]
    art['face'] = path(131, poly(*JAW), '1.3')
    # The head, neck and the middle of the torso: what every figure must hide.
    art['head'] = poly((-6, 22), (-6, 12), (-8.2, 7.4), (-6, 3), (-3.6, 1), *arc(0, -15, 11, 109, 431, 28), (3.6, 1), (6, 3), (8.2, 7.4), (6, 12),
                       (6, 22), closed=True)
    return art


if __name__ == '__main__':
    target = ROOT / 'panel_templates.json'
    target.write_text(json.dumps(templates(json.loads(target.read_text())), indent=2) + '\n')
    print('Drew ten characters and the shared face; run generate_panel.py next.')
