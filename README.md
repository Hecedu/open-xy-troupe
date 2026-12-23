# Troupe

A vocal synthesizer for the OP-XY and [Open-XY SDK](https://github.com/etcetc000/open-xy).
Choose one of ten characters, morph its vowels, and blend in a cast of four
complementary voices. Five animated singers follow your performance on screen.
The voices are synthesized from authored harmonic spectra; no recorded singers
or stock firmware are included.

![Troupe 1.1.0's screen: voice 6 singing under the centre spotlight, with four cast members lit beside it](docs/media/troupe.png)

## Demo

[![Watch the 30-second Troupe demo](docs/media/troupe-demo.jpg)](docs/media/troupe-demo.mp4?raw=true)

[Download and play the demo](docs/media/troupe-demo.mp4?raw=true) — 30 seconds, 1080p,
with synth audio recorded from the web preview of 1.0.1, before the characters
were redrawn. Hear voices 1–10, continuous vowel morphing, and the Cast blend
while the singers animate.

## Controls and presets

| Control | Behavior |
| --- | --- |
| Vowel | Morphs continuously through five vowel anchors and matching mouths. |
| Voice | Selects voices 1–10 in their existing character order and turns the carousel to that character. |
| Cast | Blends the four neighbouring characters on the carousel into the lead and widens them into a stereo choir; their figures and spotlights brighten with the blend. |
| Effort | Changes vocal brightness and projection. |

Voice 6 is the default. Twelve presets provide one starting point for each
numbered voice (**1**–**10**), plus **Low Oo** and **Solo Ah**. Notes have
character-specific attacks, delayed vibrato, independent drift and shaped
aspiration. The SDK and device own amplitude envelopes and note releases.

The ten characters stand on a carousel in Voice order, and five of them are on
stage at a time along a depth-scaled arc: the selected voice in the centre,
flanked by the four characters Cast blends with it. Changing Voice turns the
carousel the short way round until the chosen character stands in the centre,
in about 270 ms; higher voices arrive from the left and lower ones from the
right, and characters fade in and out at the wings. Five spotlights belong to
the stage, one at each place: a beam from the top of the stage with a pool on
the floor. The selected voice stands under the centre light, and the four others
come up with Cast, to two thirds of the centre's. While the carousel turns or
the characters enter, the lights and the projection marks are off, because the
OP-XY redraws everything a moving figure overlaps; they fade in over about
120 ms once the figures stand still. Each figure is one filled outline, so the
light does not show through a character. Held notes drive sway and
delayed eye closure; the last release returns the pose to rest independently of
the audio tail. Selecting a page or another track starts a 300 ms center-out
entrance when the SDK supplies display activation resets. Reduced motion places
the carousel and the formation immediately and removes sway.

![Four Troupe screens: voice 6 alone with Cast at 0, then voices 1, 7 and 9 with Cast at 90](docs/media/troupe-voices.png)

Screens are from the 1.1.0 web preview; the OP-XY uses its own font.

## What is new in 1.1.0

- **Less than a fifth of the memory.** The engine rebuilds its waves from stored
  harmonic spectra instead of keeping every wave.
- **A stereo choir on Cast.** Raising Cast now also spreads the track into a wide
  choir. At zero Cast nothing is added.
- **New characters on a carousel.** Turning Voice brings the next character to
  the centre under five spotlights.
- **A smooth screen on the OP-XY.** Each figure is one part, and the lights wait
  while figures travel.

Parameters, their saved values, presets and defaults are those of 1.0.1, so
existing projects and presets keep their settings. Those with Cast raised sound
wider than before, because of the choir.

| | 1.0.1 | 1.1.0 |
| --- | --- | --- |
| Troupe on the SDK memory meter | 973.9 KiB | 172.3 KiB |
| Stored voice data | 876,912 bytes | 67,380 bytes |
| Shared audio state | 82,448 bytes | 51,192 bytes |

The voices themselves sound nearly identical. Before the choir, over 80 notes (ten
voices, four octaves, with and without Cast), levels agree with 1.0.1 within
0.03 dB held and 0.08 dB with Vowel and Effort moving. Harmonics within 30 dB of a
note's loudest differ by 0.03 dB (median) and 0.8 dB (worst); `tools/evaluate.py`
measures this. Pitch drift and breath follow other random paths.

Some timing changed, to even out the CPU load. The first time a wave is needed, a
new note's full tone arrives up to 12 ms later than in 1.0.1; after that it starts
at once. Low notes with Cast raised take up to 46 ms to follow a control instead of
23 ms.

CPU cost is measured on hardware for each release commit and published in its
[catalog entry](https://github.com/etcetc000/open-xy/blob/main/catalog/machines.json).
CI checks this repository against the public SDK commit pinned in
[the workflow](.github/workflows/machines.yml).

## Develop and audition

Use Python 3.11+, NumPy 2.3.5, Node 22.12+, a host C++17 compiler, and Clang with
`wasm-ld` for browser builds. On macOS, Homebrew LLVM supplies a suitable Clang;
Apple's compiler can run host tests but cannot link the WebAssembly preview.
Keep an Open-XY SDK checkout beside this repository as `../open-xy`.

Machine-owned data, fidelity, roster and sanitizer checks:

```sh
python -m pip install numpy==2.3.5
OPEN_XY_SDK=../open-xy python tests/check.py
```

Run the SDK's complete machine checks and build an audition into a fresh
directory outside this repository:

```sh
export OPEN_XY_SDK=../open-xy
python "$OPEN_XY_SDK/sdk.py" test --machine . --cxx clang++ --host-cxx c++
python "$OPEN_XY_SDK/sdk.py" preview --machine . --out ../local/troupe-preview-001
python "$OPEN_XY_SDK/tools/serve_harness.py" --preview ../local/troupe-preview-001
```

Open the printed address, click **Enable audio**, and play the keyboard or
select a preset. To compare this engine with a checkout of the published one,
including A/B audio files and host cost:

```sh
python tools/evaluate.py --reference ../troupe-published --sdk ../open-xy --out ../local/troupe-evaluation-001
```

See [CONTRIBUTING.md](CONTRIBUTING.md) for regeneration and validation
requirements.

## Implementation and resources

Every authored wave is a set of harmonic magnitudes placed on one phase guide
per character, and a Cast wave is a fixed mix of five characters' magnitudes on
the lead's guide. The engine therefore stores only magnitudes and rebuilds each
256-sample wave when a note needs it:

1. Sum the weighted harmonics of up to 20 stored spectra (four pitch and vowel
   corners for the lead and each Cast companion).
2. Rotate each harmonic onto the character's phase guide into a 128-bin
   half-size spectrum.
3. Run a 128-point in-place 16-bit inverse transform whose interleaved output
   is the wave.

The work is resumable, and each callback takes only as much as a fixed budget
allows, so the busiest one stays close to the average. A note no wave is ready
for sounds its quiet onset while its anchor wave is prepared, over at most ten
callbacks (15 ms). A morph takes sixteen (23 ms) from 220 Hz up, and up to 32
(46 ms) for the lowest notes with Cast, whose waves have the most harmonics. One
table oscillator per note then plays the wave in place from a shared set of 64,
so a wave any note prepared starts the next note at once. Audio stays in 32 bits up to the output. The engine supports 24 active note
states, 256 native voice handles and bounded voice-stealing tails. Audio
callbacks allocate no memory and perform no I/O, locking or background work.

| Resource | Size |
| --- | --- |
| Harmonic magnitudes | 1,450 spectra, 8-bit square-root steps, −54 dB tail cutoff; 45,658 bytes |
| Offsets, gains, counts, phase, bin and turn tables | 19,610 bytes |
| Breath noise | 2,112 bytes, generated by `tools/generate_breath.py` |
| Shared audio state | 51,192 bytes |
| Choir stage state | 2,232 bytes per instrument track, 17,856 in all |
| Native voice handle | 16 bytes |
| Display state | 64 bytes; 216 nodes; no mutable paths |

`spectral_data.h` is generated from the authored banks in `authoring/` by
`tools/generate_spectral.py`; `tools/spectral_model.py` is a bit-exact integer
model of the engine used by the checks. Stored spectra reproduce the authored
waves to −50.8 dB (lead, median) and −53.0 dB (Cast, median).

### Choir stage

Cast also raises a stereo choir on the track's finished voice sum (`choir.h`, the
SDK's `trackStage`, SDK 1.24): four copies 7 to 20 ms late, two on each side, each
drifting in pitch by at most about 13 cents. At zero Cast the sum passes bit for
bit, and once its line holds only silence it stops working until a voice sounds.
The stage runs once per track, whatever number of notes sound. The browser
workbench does not play it; `tests/choir.cpp` checks it on the host. The catalog
entry lists its CPU cost separately from a voice's.

## Identity and publication

Troupe's permanent ID and C++ namespace are `troupe`; the display name is
**Troupe**. It requests no engine or page number: each firmware's layout assigns
and preserves them; always pass the previous build's `--layout`.
The `troupe` identity is separate from Recital and Choir: old `recital`/`choir`
presets, artwork names and project mappings do not migrate automatically. Keep
their existing firmware and layouts for older projects. Do not relabel a preserved
layout or reference manifest to make its old identity appear to be `troupe`.

Before publishing a catalog release, commit the machine and follow the SDK's
[hardware profiling guide](https://github.com/etcetc000/open-xy/blob/staging/docs/profiling.md):
build with profiling enabled, install only when authorized, collect a complete
run, and publish the generated report for that exact commit. Host estimates do not
supply catalog CPU measurements. A maintainer can measure it if hardware is
unavailable. Then update only the `troupe` entry in
`catalog/machines.json`, pinning the release tag, full commit, repository path and
generated CPU record, as the
[catalog guide](https://github.com/etcetc000/open-xy/blob/staging/docs/catalog.md#submit-a-machine)
describes.

Keep firmware, stock content and firmware-containing packages outside every
checkout. Source and preview checks do not establish device stability.

## Licence

Code, authored data and artwork are distributed under the [MIT licence](LICENSE).
Preserve the existing copyright and attribution notices when redistributing.
