#pragma once
#include <opxy/hardware/AudioFormat.hpp>
#include <opxy/system/LeasePool.hpp>
#include "voice_types.h"
namespace troupe {
const unsigned max_singers=1, active_notes=24;
// No pointers in persistent state: identical layout in native and browser builds.
struct WaveKey { opxy::u32 type, pitch, pitch_mix, vowel, vowel_mix; };
struct RenderVoice {
    // What every block reads or writes comes first and together: the device
    // fetches each 32 bytes of it anew every block.
    opxy::u32 seen_pitch; opxy::i32 seen[3]; // The controls `wanted` was worked out from.
    opxy::u32 vibrato_rate; opxy::i32 vibrato_goal, air_goal; // Of its character.
    opxy::u32 stale; // `wanted` may differ from the wave sounding.
    opxy::u32 phase[1], random, noise, initialized, active, building, fade;
    opxy::i32 gains[1], lowpass, effort;
    opxy::i32 voice_gain, breath_gain; // Where the last block's ramps ended.
    opxy::u32 vibrato_phase[1], drift_wait[1];
    opxy::i32 drift[1], drift_target[1], pitch_offset[1];
    opxy::u32 attack_phase, attack_step, vibrato_wait, vibrato_envelope, vibrato_fade_step;
    opxy::i32 vibrato_depth, air_gain;
    // Only while a wave changes.
    WaveKey wanted, current, target;
    opxy::u32 cursor, cached_build, // Callbacks since a change began; its wave is finished.
              build_stage, build_position, build_harmonics;
    // Weighted harmonic sums of the wave being prepared; see spectral.h.
    opxy::i32 spectrum[128];
};
// Per-stock-handle continuity survives eviction from the shared render pool.
// Samples are stored as output words, never as a pointer to
// a render state that may already belong to a different note.
struct Voice {
    opxy::u32 lease;
    opxy::i32 last_sample, handoff_sample;
    opxy::u32 handoff_remaining;
};
// Every wave in use or heard lately, by exact pitch/vowel/Cast key. Notes play
// these in place: each of the 24 render states names at most two entries, the
// wave it plays and the one it prepares or fades to, so at least sixteen are
// always free to hold the next wave. The oldest free entry goes first. A note
// or a control position heard before starts from its finished wave. No heap or
// pointers.
const unsigned wave_entries=64;
struct WaveTag { opxy::u32 shape, mix; }; // A packed WaveKey; shape 0 is none.
struct PreparedCache {
    opxy::i16 waves[wave_entries][258]; // One repeated sample and one of padding.
    WaveTag tags[wave_entries];
    opxy::u8 used[active_notes][2]; // Entry plus one, or 0, by render state.
    opxy::u8 holders[wave_entries]; // How many of those name each entry.
    opxy::u8 marks[wave_entries]; // A byte of each finished wave's tag, never 0, or 0: what a search reads.
    opxy::u32 next;
};
// One choir line per instrument track (choir.h): the track's sum at 16 bits.
const unsigned choir_frames=1024;
struct TrackState {
    // Its first block repeats after its last, so a block's reading never wraps.
    alignas(4) opxy::i16 line[choir_frames+66];
    opxy::i32 delay[4], step[4], mix; // Q16 frames, and how far each moves per frame.
    opxy::u32 write, slow, fast;
    opxy::u32 quiet; // Blocks of silence last written to the line, up to all of it.
};
struct Shared { opxy::LeasePool<RenderVoice,active_notes> voices; PreparedCache prepared; };
}
