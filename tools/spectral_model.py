"""Integer model of Troupe's spectral storage and wave preparation.

The authored bank is exactly "harmonic magnitudes times one phase guide per
character", and the Cast bank is a fixed linear mix of five characters'
magnitudes in the lead's guide. So the engine stores only the magnitudes
(eight-bit square-root steps) and rebuilds a note's wave with a 128-point
complex inverse FFT whose interleaved output is the 256-sample wave.

Everything here mirrors spectral.h operation for operation; tests compare the
two sample for sample. Offline only: nothing in this file runs on the device.
"""
from pathlib import Path
import json
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
AUTHORING = ROOT / 'authoring'
TYPES, PITCHES, VOWELS, FRAMES = 10, 29, 5, 256
TABLES = TYPES * PITCHES * VOWELS
# Harmonics below this level under a wave's loudest harmonic are not stored.
CUTOFF_DB = 54.0
# Stored amplitude a = (step / 255)^2 * wave maximum; accumulators carry three
# fractional bits above the i16 wave unit.
STEPS, FRACTION = 255, 3
# Prepared waves are held at this multiple of the authored amplitude: the twists
# carry 15/16 and the transform starts two bits up, just inside 16 bits.
TWIST, SCALE = 15 / 16, 15 / 4
MEMBERS = [[0, 8, 5, 9, 4], [1, 2, 9, 6, 8], [2, 6, 1, 7, 9], [3, 4, 7, 5, 6], [4, 5, 3, 0, 7],
           [5, 0, 4, 8, 3], [6, 7, 2, 3, 1], [7, 3, 6, 4, 2], [8, 9, 0, 1, 5], [9, 1, 8, 2, 0]]
SINE = np.rint(32767 * np.sin(2 * np.pi * np.arange(257) / 256)).astype(np.int64)
REVERSED = np.array([int(format(i, '07b')[::-1], 2) for i in range(128)])


def authored_bank():
    """The authored lead waves, [type, pitch, vowel, frame]."""
    rows = [np.array(line.strip().strip('{},').split(','), dtype=np.int32)
            for part in range(4) for line in (AUTHORING / f'bank_{part}.h').read_text().splitlines()]
    return np.array(rows).reshape(TYPES, PITCHES, VOWELS, FRAMES)


def authored_cast():
    return np.load(AUTHORING / 'cast_waves.npy').astype(np.int32).reshape(TYPES, PITCHES, VOWELS, FRAMES)


def phase_guide():
    """Each character's harmonic phases: source phase plus its dispersion."""
    phases = np.concatenate([np.load(AUTHORING / (name + '_source_phases.npy'))
                             for name in ('vocal_spectra', 'additional_spectra')])
    dispersion = json.loads((AUTHORING / 'bank-report.json').read_text())['phase_dispersion']
    return phases + np.array(dispersion)[:, None] * np.arange(129.) ** 2


def magnitudes(bank, guide):
    """Harmonic amplitudes along the guide, in wave units; DC and Nyquist are zero."""
    spectrum = np.fft.rfft(bank, axis=-1) / 128 * np.exp(-1j * guide)[:, None, None, :]
    amplitude = spectrum.real.clip(0)
    amplitude[..., 0] = amplitude[..., 128] = 0
    return amplitude


def quantize(amplitude):
    """Steps [.., 129], per-wave harmonic counts and gains."""
    top = amplitude.max(-1)
    kept = amplitude >= (top * 10 ** (-CUTOFF_DB / 20))[..., None]
    count = np.where(kept.any(-1), 128 - np.argmax(kept[..., ::-1], -1), 0)
    steps = np.rint(STEPS * np.sqrt(amplitude / top[..., None])).astype(np.int64)
    steps[np.arange(129)[None, None, None, :] > count[..., None]] = 0
    gain = np.rint(top * (1 << FRACTION) * 65536 / (STEPS * STEPS)).astype(np.int64)
    return steps, count, gain


def twist_tables(guide):
    """Each harmonic's two complex contributions to the half-size spectrum.

    With x[n] = sum A_h cos(2 pi h n / 256 + phase_h), z[m] = x[2m] + j x[2m+1]
    is the 128-point inverse DFT of Z, where harmonic h feeds bins h and 128-h
    (mod 128). Q15 pairs: (real, imaginary) for the first bin, then the second.
    """
    table = np.zeros((TYPES, 128, 4), dtype=np.int64)
    bins = np.zeros((128, 2), dtype=np.int64)
    for kind in range(TYPES):
        for h in range(1, 128):
            a = np.exp(1j * guide[kind, h])
            if h < 64:
                w = np.exp(2j * np.pi * h / 256)
                first, second, where = .5 * (a + 1j * w * a), .5 * np.conj(a - 1j * w * a), (h, 128 - h)
            elif h == 64:
                first, second, where = np.conj(a), 0j, (64, 64)
            else:
                k = 128 - h
                w = np.exp(2j * np.pi * k / 256)
                first, second, where = .5 * (np.conj(a) - 1j * w * np.conj(a)), .5 * (a - 1j * np.conj(w) * a), (k, h)
            table[kind, h] = np.rint(np.array([first.real, first.imag, second.real, second.imag]) * 32767 * TWIST)
            bins[h] = [2 * REVERSED[where[0]], 2 * REVERSED[where[1]]]
    return table, bins


class Model:
    def __init__(self):
        self.bank = authored_bank()
        self.guide = phase_guide()
        self.amplitude = magnitudes(self.bank, self.guide)
        self.steps, self.count, self.gain = quantize(self.amplitude)
        self.twist, self.bins = twist_tables(self.guide)

    def streams(self, kind, level, pitch, pitch_mix, vowel, vowel_mix):
        """(table index triple, gain) for every stream the engine reads, in its order."""
        amount = level * 128
        companion = (amount * 9830 + 32768) >> 16
        pm, vm = pitch_mix * 128, vowel_mix
        both = (pm * vm + 16384) >> 15
        corners = [32768 - pm - vm + both, vm - both, pm - both, both]
        result = []
        for index in range(20 if amount else 4):
            group = companion if index >> 2 else 32768 - 4 * companion
            corner = corners[index & 3]
            if not group or not corner:
                continue
            weight = (group * corner + 16384) >> 15
            where = (MEMBERS[kind][index >> 2], pitch + (index >> 1 & 1), vowel + (index & 1))
            gain = (int(self.gain[where]) * weight + 16384) >> 15
            if gain:
                result.append((where, gain))
        return result

    def wave(self, kind, level, pitch, pitch_mix, vowel, vowel_mix):
        """The prepared 256-sample wave, and the largest FFT intermediate."""
        spectrum = np.zeros(128, dtype=np.int64)
        for where, gain in self.streams(kind, level, pitch, pitch_mix, vowel, vowel_mix):
            count = int(self.count[where])
            spectrum[1:count + 1] += self.steps[where][1:count + 1] ** 2 * gain
        assert spectrum.max() < 2 ** 31
        z = np.zeros(256, dtype=np.int64)
        for h in range(1, 128):
            a = (int(spectrum[h]) + (1 << 16)) >> 17
            if not a:
                continue
            for part in range(2):
                at = self.bins[h, part]
                z[at] += (a * self.twist[kind, h, 2 * part]) >> 15
                z[at + 1] += (a * self.twist[kind, h, 2 * part + 1]) >> 15
        return inverse(z)


def inverse(z):
    """In-place radix-2 inverse FFT of 128 interleaved complex values, bit-reversed input."""
    re, im = z[0::2].copy(), z[1::2].copy()
    largest = int(max(np.abs(re).max(), np.abs(im).max()))
    half = 1
    while half < 128:
        step = 128 // half
        for group in range(0, 128, 2 * half):
            for column in range(half):
                a, b = group + column, group + column + half
                if half == 1:
                    tr, ti = re[b], im[b]
                elif half == 2 and column == 1:
                    tr, ti = -im[b], re[b]
                elif half == 2:
                    tr, ti = re[b], im[b]
                else:
                    c, s = SINE[column * step + 64], SINE[column * step]
                    # Each 16-bit product is truncated on its own, as the device's paired multiply does.
                    tr = ((re[b] * c) >> 15) - ((im[b] * s) >> 15)
                    ti = ((im[b] * c) >> 15) + ((re[b] * s) >> 15)
                re[a], im[a], re[b], im[b] = re[a] + tr, im[a] + ti, re[a] - tr, im[a] - ti
        largest = int(max(largest, np.abs(re).max(), np.abs(im).max()))
        half *= 2
    wave = np.empty(256, dtype=np.int64)
    wave[0::2], wave[1::2] = re, im
    return wave, largest
