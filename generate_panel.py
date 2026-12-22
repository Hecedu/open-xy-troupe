"""Compose the five-singer stage from ten selectable looks.

The silhouettes and the shared face come from authoring/draw_characters.py by way
of panel_templates.json, which also holds the shared mouths and eyes. Every look
uses the same face, so only its hair, ears and clothes change with Voice.
Each singer also has a spotlight: a beam from the top of the stage and a pool
of light on the floor, appended after the existing nodes. Black fills derived
from the same line art lie under each figure, so the light does not show through.
"""
from pathlib import Path
import json
import math
import re

import numpy as np

FOLDER = Path(__file__).resolve().parent
# Drawn line weight comes from the palette entries in panel_templates.json: an
# entry lends its stroke width to every node that selects it, so the widths on
# the line art itself have no effect. The black fills keep their own stroke,
# which matches the line weight so no dark rim shows around a figure.
LINE_WIDTH = '0.55'


def points(subpath):
    return [tuple(part.split()) for part in subpath.strip().rstrip('Z').strip().split('L')]


def covered(outline, grid_x, grid_y):
    """Grid cells inside a closed outline, by the even-odd crossing rule."""
    inside = np.zeros(grid_x.shape, bool)
    for index, (x1, y1) in enumerate(outline):
        x2, y2 = outline[(index + 1) % len(outline)]
        if y1 != y2:
            inside ^= ((y1 > grid_y) != (y2 > grid_y)) & (grid_x < (x2 - x1) * (grid_y - y1) / (y2 - y1) + x1)
    return inside


def fill_outline(path, head):
    """The area a silhouette's line art encloses, as closed outlines for a fill.

    The line art itself is untouched: this is a second path that lies under it.
    Every stroke of three or more points closes into an outline. The device
    draws streaks from outlines without area or with a turn close to straight
    back, so those are left out, as are details already inside a larger
    outline or the head and torso fill every figure has. All outlines turn the same way, so overlaps fill.
    """
    grid_x, grid_y = np.meshgrid(np.arange(-30, 30, .25) + .13, np.arange(-42, 32, .25) + .13)
    shared = covered([(float(x), float(y)) for x, y in points(head[1:])], grid_x, grid_y)
    outlines = []
    for subpath in re.search(r' d="M([^"]*)"', path).group(1).split('M'):
        text = points(subpath)
        outline = [(float(x), float(y)) for x, y in text]
        count = len(outline)
        if count < 3:
            continue
        turns = []
        for index in range(count):
            (px, py), (qx, qy), (rx, ry) = outline[index - 1], outline[index], outline[(index + 1) % count]
            ax, ay, bx, by = qx - px, qy - py, rx - qx, ry - qy
            cosine = (ax * bx + ay * by) / (math.hypot(ax, ay) * math.hypot(bx, by))
            turns.append(180 - math.degrees(math.acos(max(-1, min(1, cosine)))))
        area = sum(outline[index][0] * outline[(index + 1) % count][1]
                   - outline[(index + 1) % count][0] * outline[index][1] for index in range(count)) / 2
        if abs(area) < 1 or min(turns) < 5:
            continue
        outlines.append((text if area > 0 else text[::-1], covered(outline, grid_x, grid_y)))
    kept = []
    for index, (text, cells) in enumerate(outlines):
        inside_another = any(other != index and (cells & others).sum() > .9 * cells.sum()
                             and (others.sum(), other) > (cells.sum(), index)
                             for other, (_, others) in enumerate(outlines))
        if not inside_another and (cells & shared).sum() <= .98 * cells.sum():
            kept.append('M' + 'L'.join(f'{x} {y}' for x, y in text) + 'Z')
    return ''.join(kept)


def generate():
    art = json.loads((FOLDER / 'panel_templates.json').read_text())
    count, singers, mouths = len(art['bodies']), 5, 17
    body = singers * mouths
    eyes = body + singers * count
    closed, projection, background, face = eyes + 5, eyes + 10, eyes + 15, eyes + 16
    beam, pool = face + singers, face + 2 * singers
    head_fill, body_fill = pool + singers, pool + 2 * singers

    def node(template, index):
        return re.sub(r'id="troupe_node_\d+"', f'id="troupe_node_{index}"', template)

    def fill(outline, index):
        return f'<path id="troupe_node_{index}" d="{outline}" fill="#000000" stroke="#000000" stroke-width="{LINE_WIDTH}"/>'

    head = art['head']
    fills = [fill_outline(path, head) for path in art['bodies']]
    lines = ['<g id="troupe_panel">', node(art['background'], background)]
    # Light lies under every figure: the wings first, the lead's last.
    for template, first in ((art['spot_beam'], beam), (art['spot_pool'], pool)):
        lines.extend(node(template, first + singer) for singer in (3, 4, 1, 2, 0))
    # Each figure is solid: black fills under its line art. Figures
    # are drawn whole, from the wings to the lead, so nearer ones cover farther.
    for singer in (3, 4, 1, 2, 0):
        lines.append(fill(head, head_fill + singer))
        lines.extend(fill(outline, body_fill + singer * count + index) for index, outline in enumerate(fills))
        lines.extend(node(path, body + singer * count + index) for index, path in enumerate(art['bodies']))
        lines.append(node(art['face'], face + singer))
        lines.extend(node(path, singer * mouths + index) for index, path in enumerate(art['mouths']))
        lines.extend((node(art['open_eyes'], eyes + singer),
                      node(art['closed_eyes'], closed + singer),
                      node(art['projection'], projection + singer)))
    lines.extend(art['palette'])
    lines.append('</g>')
    return '\n'.join(lines) + '\n'


if __name__ == '__main__':
    (FOLDER / 'panel.svg.fragment').write_text(generate())
    print('Generated ten looks, five singers, shared faces, eyes, 17 mouths and five spotlights, solid fills; 221 nodes.')
