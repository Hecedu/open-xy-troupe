#pragma once
#include <opxy/audio.hpp>
#include <opxy/lease_pool.hpp>
#include "voice_types.h"
namespace troupe {
const unsigned max_singers=1, active_notes=24;
// No pointers in persistent state: identical layout in native and browser builds.
struct WaveKey { opxy::u32 type, pitch, pitch_mix, vowel, vowel_mix; };
struct RenderVoice {
    opxy::i16 tables[2][258]; // One repeated sample and one of padding.
    // Weighted harmonic sums of the wave being prepared; see spectral.h.
    opxy::i32 spectrum[128];
    WaveKey current, target;
    opxy::u32 build_stage, build_position, build_harmonics;
    opxy::u32 phase[1], random, initialized, active, building, cursor, fade, age, cached_build;
    opxy::i32 gains[1], lowpass, effort;
    // Two dormant companion timers retain the approved shared PRNG schedule.
    opxy::u32 vibrato_phase[1], drift_wait[1], companion_drift_wait[2];
    opxy::i32 drift[1], drift_target[1], pitch_offset[1];
    opxy::u32 attack_phase, attack_step, vibrato_wait, vibrato_envelope, vibrato_fade_step;
    opxy::i32 vibrato_depth;
    opxy::i32 air_low, air_floor, air_gain;
};
// Per-stock-handle continuity survives eviction from the shared render pool.
// Samples are stored in the engine's i16 output units, never as a pointer to
// a render state that may already belong to a different note.
struct Voice {
    opxy::u32 lease;
    opxy::i32 last_sample, handoff_sample;
    opxy::u32 handoff_remaining;
};
// Completed, immutable waves by exact pitch/vowel/Cast key. A note or a control
// position heard before starts from its finished wave instead of preparing it
// again. Sixty-four entries cover the 24-note pool plus turnover without
// per-track ownership. No heap or pointers.
struct PreparedCache {
    opxy::i16 waves[64][256];
    WaveKey keys[64];
    opxy::u32 count, next;
};
// One choir line per instrument track (choir.h): the track's sum at 16 bits.
const unsigned choir_frames=1024;
struct TrackState {
    opxy::i16 line[choir_frames+2]; // One repeated sample and one of padding.
    opxy::i32 delay[4], mix;
    opxy::u32 write, slow, fast;
};
struct Shared { opxy::LeasePool<RenderVoice,active_notes> voices; PreparedCache prepared; };
}
