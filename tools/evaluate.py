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


def build(source, include, sdk, out, cxx):
    subprocess.run([cxx, '-std=c++17', '-O2', '-I', str(include), '-I', str(sdk / 'sdk' / 'include'),
                    '-o', str(out), str(source)], check=True)
    return out


def render(binary, moving):
    raw = subprocess.run([str(binary), str(int(moving))], check=True, capture_output=True).stdout
    return np.frombuffer(raw, dtype='<i2').reshape(CASES, BLOCKS * 64).astype(np.float64)


def decibels(error, reference):
    return 10 * np.log10(np.maximum((error ** 2).sum(-1), 1e-9) / (reference ** 2).sum(-1))


def harmonic_difference(a, b, floor_db=-30):
    """Magnitude differences, in dB, of spectral peaks within floor_db of each case's loudest."""
    window = np.hanning(a.shape[-1])
    x, y = np.abs(np.fft.rfft(a * window)), np.abs(np.fft.rfft(b * window))
    strong = x >= x.max(-1, keepdims=True) * 10 ** (floor_db / 20)
    return np.abs(20 * np.log10(np.maximum(y[strong], 1e-9) / x[strong]))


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
        # The reference plays its nearest lead anchor for the first ~30 ms,
        # this engine the exact wave; compare the note bodies separately.
        body = slice(4410, None)
        whole, settled = decibels(b - a, a), decibels(b[:, body] - a[:, body], a[:, body])
        level = 20 * np.log10(np.sqrt((b[:, body] ** 2).mean(-1)) / np.sqrt((a[:, body] ** 2).mean(-1)))
        report[name] = dict(
            cases=CASES,
            whole_error_db=dict(median=float(np.median(whole)), p95=float(np.percentile(whole, 95)), worst=float(whole.max())),
            body_error_db=dict(median=float(np.median(settled)), p95=float(np.percentile(settled, 95)), worst=float(settled.max())),
            body_level_db=dict(median=float(np.median(level)), worst=float(np.abs(level).max())),
            peak=dict(reference=float(np.abs(a).max()), spectral=float(np.abs(b).max())))
        if not moving:
            difference = harmonic_difference(a[:, 22050:], b[:, 22050:])
            report[name]['strong_harmonic_db'] = dict(median=float(np.median(difference)),
                                                      p95=float(np.percentile(difference, 95)), worst=float(difference.max()))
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
