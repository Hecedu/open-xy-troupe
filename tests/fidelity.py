"""Sound fidelity of the spectral engine against the authored bank.

The compiled engine must equal tools/spectral_model.py sample for sample, and
both must stay close to the authored lead and Cast waves they replace: every
anchor, and the blends between anchors that the bank renderer interpolated.
"""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import numpy as np

from support import MACHINE, SDK
sys.path.insert(0, str(MACHINE / 'tools'))
import spectral_model as model


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def engine_waves(binary, keys):
    lines = '\n'.join(' '.join(map(str, key)) for key in keys).encode()
    raw = subprocess.run([str(binary)], input=lines, capture_output=True, check=True).stdout
    return np.frombuffer(raw, dtype='<i2').reshape(len(keys), 256).astype(np.int64)


def decibels(error, reference):
    return 10 * np.log10((error.astype(float) ** 2).sum(-1) / (reference.astype(float) ** 2).sum(-1))


def main():
    m = model.Model()
    cast = model.authored_cast()
    compiler = shutil.which(os.environ.get('CXX', 'c++'))
    require(compiler, 'Set CXX to a host C++17 compiler')
    with tempfile.TemporaryDirectory(prefix='troupe-fidelity-') as scratch:
        binary = Path(scratch) / ('wave_dump' + ('.exe' if os.name == 'nt' else ''))
        subprocess.run([compiler, '-std=c++17', '-O2', '-I' + str(SDK / 'sdk/include'), '-I' + str(MACHINE),
                        str(MACHINE / 'tools/wave_dump.cpp'), '-o', str(binary)], check=True)
        anchors = [(kind, level, pitch, 0, vowel, 0) for level in (0, 256) for kind in range(10)
                   for pitch in range(29) for vowel in range(5)]
        waves = engine_waves(binary, anchors).reshape(2, 10, 29, 5, 256)
        rng = np.random.default_rng(20261215)
        keys = []
        for _ in range(600):
            pitch, vowel = int(rng.integers(28)), int(rng.integers(4))
            keys.append((int(rng.integers(10)), int(rng.integers(257)), pitch, int(rng.integers(256)),
                         vowel, int(rng.integers(32768))))
        blends = engine_waves(binary, keys)
    # The offline model is the engine, operation for operation.
    for index in rng.choice(len(anchors), 300, replace=False):
        kind, level, pitch, _, vowel, _ = anchors[index]
        require(np.array_equal(m.wave(*anchors[index])[0], waves[level // 256, kind, pitch, vowel]),
                'Engine and model prepare identical anchors')
    for key, wave in zip(keys[:200], blends):
        require(np.array_equal(m.wave(*key)[0], wave), 'Engine and model prepare identical blends')
    waves, blends = waves / model.SCALE, blends / model.SCALE
    lead, full = decibels(waves[0] - m.bank, m.bank), decibels(waves[1] - cast, cast)
    for name, error in (('lead', lead), ('Cast', full)):
        require(np.median(error) < -49 and error.max() < -42,
                f'{name} anchors stay within -49 dB median / -42 dB worst of the authored waves')
    # Strong harmonics: magnitude error of every component within 30 dB of its wave's loudest.
    for name, ours, theirs in (('lead', waves[0], m.bank), ('Cast', waves[1], cast)):
        a, b = np.abs(np.fft.rfft(theirs, axis=-1)), np.abs(np.fft.rfft(ours, axis=-1))
        strong = a >= a.max(-1, keepdims=True) * 10 ** (-30 / 20)
        difference = np.abs(20 * np.log10(b[strong] / a[strong]))
        require(np.median(difference) < .06 and difference.max() < .6,
                f'{name} strong harmonics stay within 0.06 dB median / 0.6 dB worst')
    # Between anchors the bank renderer interpolated time-domain waves; with one
    # phase guide per character that is the same wave this engine prepares.
    errors = []
    for (kind, level, pitch, pitch_mix, vowel, vowel_mix), wave in zip(keys, blends):
        def blend(bank):
            low = bank[kind, pitch, vowel] + (bank[kind, pitch, vowel + 1] - bank[kind, pitch, vowel]) * (vowel_mix / 32768)
            high = bank[kind, pitch + 1, vowel] + (bank[kind, pitch + 1, vowel + 1] - bank[kind, pitch + 1, vowel]) * (vowel_mix / 32768)
            return low + (high - low) * (pitch_mix / 256)
        expected = blend(m.bank.astype(float))
        expected += (blend(cast.astype(float)) - expected) * (level / 256)
        errors.append(decibels(wave - expected, expected))
    require(np.median(errors) < -49 and max(errors) < -42, 'Blends stay within -49 dB median / -42 dB worst of the bank renderer')
    print('PASS: engine equals its offline model; %d anchors: lead %.1f dB median / %.1f worst, Cast %.1f / %.1f; '
          '%d blends %.1f / %.1f against the authored bank.' % (
              len(anchors), np.median(lead), lead.max(), np.median(full), full.max(),
              len(keys), np.median(errors), max(errors)))


if __name__ == '__main__':
    main()
