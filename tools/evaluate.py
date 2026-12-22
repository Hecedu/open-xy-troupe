"""Compare this engine with the bank reference: sound, and host render time.

    python tools/evaluate.py --reference <Troupe v1.0.1 checkout> --sdk ../open-xy --out <new folder>

The reference is the published bank renderer (commit 0361d82, whose audio the
approved file-bank builds reproduce exactly). Both real engines are compiled
and driven with identical notes, owners and control motion. Writes same-gain
A/B WAV files and report.json. Host timings are not device measurements.
"""
from pathlib import Path
import argparse
import json
import subprocess
import sys
import wave
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
BLOCKS, CASES = 862, 80
NOTES = [note for _ in range(10) for note in (36, 54, 72, 90) for _ in range(2)]  # render_cases.cpp


def build(source, include, sdk, out, cxx):
    subprocess.run([cxx, '-std=c++17', '-O2', '-I', str(include), '-I', str(sdk / 'sdk' / 'include'),
                    '-o', str(out), str(source)], check=True)
    return out


def render(binary, moving):
    raw = subprocess.run([str(binary), str(int(moving))], check=True, capture_output=True).stdout
    return np.frombuffer(raw, dtype='<i2').reshape(CASES, BLOCKS * 64).astype(np.float64)


def harmonic_differences(a, b, floor_db):
    """Level differences, in dB, of every harmonic within floor_db of its note's loudest.

    The engines draw their pitch drift and breath from different random paths,
    so samples cannot be compared one by one. Each harmonic's energy is summed
    over the half harmonic on either side of it, which drift never leaves.
    """
    window, frequencies = np.hanning(a.shape[-1]), np.fft.rfftfreq(a.shape[-1], 1 / 44100)
    result = []
    for x, y, note in zip(a, b, NOTES):
        fundamental = 440 * 2 ** ((note - 69) / 12)
        number = np.floor(frequencies / fundamental + .5).astype(int)
        most = min(40, int(18000 / fundamental))
        energy = [np.bincount(number, np.abs(np.fft.rfft(case * window)) ** 2)[1:most + 1] for case in (x, y)]
        strong = energy[0] >= energy[0].max() * 10 ** (floor_db / 10)
        result.append(np.abs(10 * np.log10(energy[1][strong] / energy[0][strong])))
    return np.concatenate(result)


SCENARIOS = (('new note, A3, default controls', ['57']),
             ('new note, C2', ['36']),
             ('new note, C6', ['84']),
             ('A3, Vowel moved while held', ['57', '.5', '.55', '.45', '.5', '1']),
             ('E1 under full Cast, Vowel moved while held', ['28', '.5', '.55', '1', '.5', '1']))


def host_cost(binaries, rounds=5):
    """Median estimated instructions per voice block over 48 blocks of a fresh note: mean and worst block.

    Each run starts 256 independent cold voices, so nothing is served from a
    cache: this is the most preparation either engine ever does. Engines
    alternate to cancel drift.
    """
    result = {}
    for label, arguments in SCENARIOS:
        samples = {name: [] for name in binaries}
        for _ in range(rounds):
            for name, binary in binaries.items():
                tail = subprocess.run([str(binary), *arguments], check=True, capture_output=True, text=True).stdout.split()
                samples[name].append((float(tail[-3]), float(tail[-1])))
        result[label] = {name: dict(mean=float(np.median([m for m, _ in values])), peak=float(np.median([p for _, p in values])))
                         for name, values in samples.items()}
    return result


def write_wav(path, cases):
    gap = np.zeros(6615)
    data = np.concatenate([np.concatenate((case, gap)) for case in cases])
    with wave.open(str(path), 'wb') as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(44100)
        file.writeframes(np.clip(np.rint(data), -32768, 32767).astype('<i2').tobytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, required=True)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--cxx', default='c++')
    arguments = parser.parse_args()
    arguments.out.mkdir(parents=True)
    driver = ROOT / 'tools' / 'render_cases.cpp'
    ours = build(driver, ROOT, arguments.sdk, arguments.out / 'render-spectral', arguments.cxx)
    theirs = build(driver, arguments.reference, arguments.sdk, arguments.out / 'render-bank', arguments.cxx)
    profiler = ROOT / 'tools' / 'profile.cpp'
    report = {}
    for name, moving in (('held', False), ('moving', True)):
        a, b = render(theirs, moving), render(ours, moving)
        # Onsets differ by design: compare what each note settles to.
        body = slice(22050, None)
        level = 20 * np.log10(np.sqrt((b[:, body] ** 2).mean(-1)) / np.sqrt((a[:, body] ** 2).mean(-1)))
        report[name] = dict(
            cases=CASES,
            level_db=dict(median=float(np.median(np.abs(level))), worst=float(np.abs(level).max())),
            peak=dict(reference=float(np.abs(a).max()), spectral=float(np.abs(b).max())))
        for floor in (-30, -50):
            difference = harmonic_differences(a[:, body], b[:, body], floor)
            report[name][f'harmonics_within_{-floor}_db'] = dict(
                median=float(np.median(difference)), p99=float(np.percentile(difference, 99)), worst=float(difference.max()))
        write_wav(arguments.out / f'{name}-bank.wav', a)
        write_wav(arguments.out / f'{name}-spectral.wav', b)
        write_wav(arguments.out / f'{name}-ab.wav', [x for pair in zip(a[::8], b[::8]) for x in pair])
    report['host_cost_instructions_per_block'] = host_cost({
        'reference': build(profiler, arguments.reference, arguments.sdk, arguments.out / 'profile-bank', arguments.cxx),
        'spectral': build(profiler, ROOT, arguments.sdk, arguments.out / 'profile-spectral', arguments.cxx)})
    (arguments.out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
