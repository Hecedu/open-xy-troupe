# Contributing

Keep audio, drawing, presets, generators and tests in this repository. Implement
through the Open-XY public headers. Contributor callbacks contain no assembly,
raw firmware addresses, OS headers or platform conditionals. Audio callbacks must
not allocate, block, log, perform I/O or call graphics. Propose missing SDK
interfaces in a separate SDK pull request against `staging`.

Use the commands in README.md to run the SDK machine checks and
`OPEN_XY_SDK=../open-xy python tests/check.py`. That script regenerates
`spectral_data.h` and requires an exact match, compares the engine's integer
model with the authored banks (`tests/fidelity.py`), checks the roster and
artwork, and runs the wave-building, polyphony, handoff and cache tests under
the address and undefined-behavior sanitizers. `tests/spectral.cpp` holds a
frozen fingerprint of every rebuilt wave and checks that each build fits its
callback budget and 16-bit range; changing it requires an intentional sound
change and a new comparison with `tools/evaluate.py`.

`tests/carousel.cpp` checks the display: with the carousel at rest every frame
equals the preceding five-figure arc (`tests/arc_reference.h`, kept verbatim),
every turn ends with the selected voice between its Cast companions, the
motion is continuous, bounded in time and independent of the frame rate, and
the five spotlights never move: at rest the centre is lit and the others follow
Cast. While figures travel the lights are off, and a moving frame may redraw at
most twenty parts, because redraw is what limits the frame rate on the device.
`authoring/draw_characters.py` draws the ten characters and their shared face
from straight edges, circles and arcs and writes them into `panel_templates.json`.
`generate_panel.py` then composes the stage, joining each figure's closed strokes
into one filled outline. `tests/roster.py` checks that both regenerate exactly, that
every figure stands on the same ground line, and that the artwork stays within
its point budget and the SDK's 128 KiB limit.

The SDK reads every `.cpp` and `.h` under this folder, including `tools/` and
`tests/`, so none of them may contain conditional compilation.

`authoring/` holds the spectral sources, the bank generators and the banks they
produce. The engine does not include the banks; they are the source that
`spectral_data.h` is derived from and the reference the fidelity check uses.
The generators use NumPy 2.3.5 and write beside themselves. In a disposable
source copy, run:

```sh
python authoring/generate_characters.py
python authoring/generate_bank.py
python authoring/pack_bank.py
python authoring/generate_cast.py
python authoring/draw_characters.py
python generate_panel.py
python tools/generate_spectral.py
```

`generate_cast.py` writes `cast_members.h` into `authoring/`; copy it to the
root if the roster changes. Voice-authoring float64 intermediates allow at most
32 machine epsilons of relative roundoff across math libraries.
`author_predictors.py` is an optional offline authoring tool.

`baseline_tests/` preserves the earlier engine's exact-bank tests, frozen
fixtures and golden values unchanged. They describe the bank engine, do not
build against this one, and are not run by `tests/check.py` or the SDK. Keep
them as the record of the earlier behavior.

Before publishing source, audit the staged tree and complete Git history for
private firmware, archives, executable payloads, credentials and device records.
Keep source-only audit reports outside this checkout. Source publication
and catalog releases use separate workflows.

Preserve parameter IDs, ordering, meanings and defaults after publication.
Presets store normalized Voice values. Existing six-character Choir presets need
Voice reselected by name for the current ten-character ordering. Troupe's ID is
`troupe`; old `recital`/`choir` project mappings do not migrate automatically.
Do not replace an existing Recital or Choir layout entry silently.

Pin the compatible SDK revision in CI for each release. Before tagging a new revision for catalog publication, collect hardware
CPU measurements for that exact committed source. Do not publish private raw
captures, device metadata, firmware or firmware-containing packages. Hardware
installation and diagnostics require explicit authorization.
