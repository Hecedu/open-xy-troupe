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
    require(definition['parameters'][1]['mapping']['labels'] == labels, 'Requested paired logical order')
    for index, name in enumerate(labels):
        require(int(definition['presets'][name]['register'] * 10) == index, 'Numbered presets select their own character')
    for name in ('Low Oo', 'Solo Ah'):
        require(int(definition['presets'][name]['register'] * 10) == 5, 'Existing utility presets remain voice 6')
    require(len(definition['presets']) == 12, 'Twelve published presets')
    panel = (FOLDER / 'panel.svg.fragment').read_text()
    require(load('generate_panel').generate() == panel, 'Exact artwork regeneration')
    require(len(panel.encode()) <= 128 * 1024, 'Artwork fits the SDK limit')
    ids = [int(number) for number in re.findall(r'id="troupe_node_(\d+)"', panel)]
    require(sorted(ids) == list(range(221)), 'Every native node has exactly one authored path')
    art = json.loads((FOLDER / 'panel_templates.json').read_text())
    require(load('authoring/draw_characters').templates(art) == art, 'Exact character drawing regeneration')
    for body in art['bodies']:
        commands = re.findall(r'[ML](-?[\d.]+) (-?[\d.]+)', body)
        require(len(commands) <= 101 and body.count('M') <= 22, 'Each figure stays within its drawing budget')
        require(max(float(y) for _, y in commands) == 29, 'Every figure stands on the same ground line')
    # Filling the figures leaves their line art exactly as authored.
    for template in art['bodies'] + [art['face']] + art['mouths'] + [art['closed_eyes'], art['projection']]:
        outline = re.search(r' d="[^"]*"', template).group(0)
        require(panel.count(outline + ' fill="none"') == 5, 'Line art is unchanged and stays unfilled')
    require(len(re.findall(r'<path [^>]*fill="#000000" stroke="#000000" stroke-width="0.55"/>', panel)) == 5 * 11,
            'One black fill under every head and silhouette, no wider than its line art')
    palette = [line for line in panel.splitlines() if 'id="troupe_palette_' in line]
    require(len(palette) == 16 and all('stroke-width="0.55"' in line for line in palette),
            'Every shade draws the characters at the same light line weight')
    require(len(set(re.sub(r'id="[^"]+"', '', path) for path in art['bodies'])) == 10,
            'Ten distinct authored silhouettes')
    print('PASS: published controls and twelve presets, ten unique silhouettes, five spotlights, solid fills and complete regenerated artwork.')


if __name__ == '__main__':
    main()
