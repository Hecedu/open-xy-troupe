"""Compose the five-singer stage from ten selectable looks.

The silhouettes and the shared face come from authoring/draw_characters.py by way
of panel_templates.json, which also holds the shared mouths and eyes. Every look
uses the same face, so only its hair, ears and clothes change with Voice.
Each singer also has a spotlight: a beam from the top of the stage and a pool
of light on the floor. Each figure is filled black, so the light does not show
through.
"""
from pathlib import Path
import json
import math
import re

FOLDER = Path(__file__).resolve().parent
# Drawn line weight comes from the palette entries in panel_templates.json: an
# entry lends its stroke width to every node that selects it, so the widths on
# the line art itself have no effect. The black fills keep their own stroke,
# which matches the line weight so no dark rim shows around a figure.
LINE_WIDTH = '0.55'


def points(subpath):
    return [tuple(part.split()) for part in subpath.strip().rstrip('Z').strip().split('L')]


def figure(path, face):
    """One filled outline of a whole figure, and the open lines that cannot fill.

    A figure drawn as one part costs the device far less to move than separate
    fills, line art and face. Every stroke that encloses area joins the filled
    outline, the face included. The device draws streaks from filled outlines
    without area or with a turn close to straight back, so those stay lines.
    All filled outlines turn the same way, so overlaps fill.
    """
    solid, lines = [], []
    for subpath in [part for art in (path, face) for part in re.search(r' d="M([^"]*)"', art).group(1).split('M')]:
        text = points(subpath)
        outline = [(float(x), float(y)) for x, y in text]
        count, turns, area = len(outline), [0], 0
        if count >= 3:
            turns = []
            for index in range(count):
                (px, py), (qx, qy), (rx, ry) = outline[index - 1], outline[index], outline[(index + 1) % count]
                ax, ay, bx, by = qx - px, qy - py, rx - qx, ry - qy
                cosine = (ax * bx + ay * by) / (math.hypot(ax, ay) * math.hypot(bx, by))
                turns.append(180 - math.degrees(math.acos(max(-1, min(1, cosine)))))
            area = sum(outline[index][0] * outline[(index + 1) % count][1]
                       - outline[(index + 1) % count][0] * outline[index][1] for index in range(count)) / 2
        if abs(area) < 1 or min(turns) < 5:
            lines.append('M' + subpath.strip())
            continue
        closed = 'Z' if subpath.strip().endswith('Z') else ''
        solid.append('M' + 'L'.join(f'{x} {y}' for x, y in (text if area > 0 else text[::-1])) + closed)
    if not lines:
        raise ValueError('Every figure needs at least one open line for its line node')
    return ''.join(solid), ''.join(lines)


def generate():
    art = json.loads((FOLDER / 'panel_templates.json').read_text())
    count, singers, mouths = len(art['bodies']), 5, 17
    body = singers * mouths
    eyes = body + singers * count
    closed, projection, background, head_fill = eyes + 5, eyes + 10, eyes + 15, eyes + 16
    beam, pool, body_fill = head_fill + singers, head_fill + 2 * singers, head_fill + 3 * singers

    def node(template, index):
        return re.sub(r'id="troupe_node_\d+"', f'id="troupe_node_{index}"', template)

    def drawn(outline, index, fill, stroke):
        return f'<path id="troupe_node_{index}" d="{outline}" fill="{fill}" stroke="{stroke}" stroke-width="{LINE_WIDTH}"/>'

    head = art['head']
    figures = [figure(path, art['face']) for path in art['bodies']]
    lines = ['<g id="troupe_panel">', node(art['background'], background)]
    # Light lies under every figure: the wings first, the lead's last.
    for template, first in ((art['spot_beam'], beam), (art['spot_pool'], pool)):
        lines.extend(node(template, first + singer) for singer in (3, 4, 1, 2, 0))
    # Each figure is solid. Figures
    # are drawn whole, from the wings to the lead, so nearer ones cover farther.
    for singer in (3, 4, 1, 2, 0):
        lines.append(drawn(head, head_fill + singer, '#000000', '#000000'))
        lines.extend(drawn(solid, body_fill + singer * count + index, '#000000', '#cccccc') for index, (solid, _) in enumerate(figures))
        lines.extend(drawn(detail, body + singer * count + index, 'none', '#cccccc') for index, (_, detail) in enumerate(figures))
        lines.extend(node(path, singer * mouths + index) for index, path in enumerate(art['mouths']))
        lines.extend((node(art['open_eyes'], eyes + singer),
                      node(art['closed_eyes'], closed + singer),
                      node(art['projection'], projection + singer)))
    lines.extend(art['palette'])
    lines.append('</g>')
    return '\n'.join(lines) + '\n'


if __name__ == '__main__':
    (FOLDER / 'panel.svg.fragment').write_text(generate())
    print('Generated ten looks, five singers, shared faces, eyes, 17 mouths and five spotlights, one filled outline a figure; 216 nodes.')
