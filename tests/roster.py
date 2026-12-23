"""Roster, presets and deterministic artwork authoring."""
from pathlib import Path
import importlib.util
import json
import re

FOLDER = Path(__file__).resolve().parents[1]


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def load(name):
    spec = importlib.util.spec_from_file_location(name, FOLDER / f'{name}.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def main():
    definition = json.loads((FOLDER / 'definition.json').read_text())
    labels = [str(number) for number in range(1, 11)]
    require([p['id'] for p in definition['parameters']] == ['vowel', 'register', 'ensemble', 'breath'],
            'Published parameter IDs and order')
    require([p['default'] for p in definition['parameters']] == [.5, .55, .45, .5], 'Published defaults')
    require([choice['label'] for choice in definition['parameters'][1]['mapping']['labels']] == labels, 'Requested paired logical order')
    for index, name in enumerate(labels):
        require(int(definition['presets'][name]['register'] * 10) == index, 'Numbered presets select their own character')
    for name in ('Low Oo', 'Solo Ah'):
        require(int(definition['presets'][name]['register'] * 10) == 5, 'Existing utility presets remain voice 6')
    require(len(definition['presets']) == 12, 'Twelve published presets')
    panel = (FOLDER / 'panel.svg.fragment').read_text()
    require(load('generate_panel').generate() == panel, 'Exact artwork regeneration')
    require(len(panel.encode()) <= 128 * 1024, 'Artwork fits the SDK limit')
    ids = [int(number) for number in re.findall(r'id="troupe_node_(\d+)"', panel)]
    require(sorted(ids) == list(range(216)), 'Every native node has exactly one authored path')
    art = json.loads((FOLDER / 'panel_templates.json').read_text())
    require(load('authoring/draw_characters').templates(art) == art, 'Exact character drawing regeneration')
    for body in art['bodies']:
        commands = re.findall(r'[ML](-?[\d.]+) (-?[\d.]+)', body)
        require(len(commands) <= 101 and body.count('M') <= 22, 'Each figure stays within its drawing budget')
        require(max(float(y) for _, y in commands) == 29, 'Every figure stands on the same ground line')
    for template in art['mouths'] + [art['closed_eyes'], art['projection']]:
        outline = re.search(r' d="[^"]*"', template).group(0)
        require(panel.count(outline + ' fill="none"') == 5, 'Line art is unchanged and stays unfilled')

    # A figure is one filled outline plus open lines: between them they hold
    # every stroke of its body and face once, whichever way round it is drawn.
    def strokes(*paths):
        found = []
        for path in paths:
            for part in re.search(r' d="M([^"]*)"', path).group(1).split('M'):
                run = tuple(tuple(map(float, p.split())) for p in part.strip().rstrip('Z').strip().split('L'))
                found.append((min(run, run[::-1]), part.strip().endswith('Z')))
        return sorted(found)
    nodes = {int(number): path for path, number in re.findall(r'(<path [^>]*id="troupe_node_(\d+)"[^>]*>)', panel)}
    for singer in range(5):
        for look, body in enumerate(art['bodies']):
            lines, solid = nodes[85 + singer * 10 + look], nodes[166 + singer * 10 + look]
            require('fill="none"' in lines and 'fill="#000000"' in solid, 'The outline is filled and the open lines are not')
            require(strokes(lines, solid) == strokes(body, art['face']), 'A figure keeps every authored stroke')
        require(art['head'] in nodes[151 + singer] and 'fill="#000000" stroke="#000000"' in nodes[151 + singer],
                'Black lies under every neck')
    palette = [line for line in panel.splitlines() if 'id="troupe_palette_' in line]
    require(len(palette) == 16 and all('stroke-width="0.55"' in line for line in palette),
            'Every shade draws the characters at the same light line weight')
    require(len(set(re.sub(r'id="[^"]+"', '', path) for path in art['bodies'])) == 10,
            'Ten distinct authored silhouettes')
    print('PASS: published controls and twelve presets, ten unique silhouettes, five spotlights, solid fills and complete regenerated artwork.')


if __name__ == '__main__':
    main()
