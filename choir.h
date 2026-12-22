#pragma once
#include <opxy/audio.hpp>
#include <opxy/q31.hpp>
#include "core.h"
#include "effort.h"
#include "sine.h"
namespace troupe {
// The choir: one stage per track, on its finished stereo voice sum. Four
// singers, two on each side, repeat the sum 7-19 ms late, each drifting in
// pitch on its own mix of a slow and a fast sine (at most about 13 cents).
// Cast fades them in while the direct sound steps back, so loudness holds.
// At zero Cast the sum passes bit for bit. Cost is per track, not per note.
const unsigned choir_singers=4;
const opxy::u32 choir_mask=choir_frames-1;
// Centre delays in frames, left pair then right pair; no simple ratios.
const opxy::i32 choir_centre[choir_singers]={397,701,523,809};
const opxy::u32 choir_slow_offset[choir_singers]={0u,0x80000000u,0x40000000u,0xc0000000u};
const opxy::u32 choir_fast_offset[choir_singers]={0u,0x61000000u,0xb7000000u,0x2d000000u};
// Phase per 64-frame block: 0.55 Hz and 2.3 Hz.
const opxy::u32 choir_slow_rate=3428193u,choir_fast_rate=14336080u;
// Depths in frames (1.4 ms and 0.18 ms).
const opxy::i32 choir_slow_depth=60,choir_fast_depth=8;
// Interpolated: the slow sine moves a fifth of a table step per block, and
// whole steps would be heard as pitch jumps.
inline opxy::i32 choir_sine(opxy::u32 phase){
    const opxy::u32 index=phase>>24;
    const opxy::i32 a=sine[index],b=sine[index+1];
    return a+(b-a)*static_cast<opxy::i32>((phase>>12)&4095)/4096;
}
inline opxy::i32 choir_delay(const TrackState& state,unsigned singer){
    const opxy::i32 slow=choir_sine(state.slow+choir_slow_offset[singer]);
    const opxy::i32 fast=choir_sine(state.fast+choir_fast_offset[singer]);
    // Q15 sine times frames, doubled: Q16 frames.
    return choir_centre[singer]*65536+(slow*choir_slow_depth+fast*choir_fast_depth)*2;
}
inline void track_reset(TrackState& state,Shared&,opxy::u32 track){
    // Tracks start at different points so two choirs never move together.
    state.slow=track*0x1d000000u;state.fast=track*0x35000000u;
    for(unsigned j=0;j<choir_singers;++j)state.delay[j]=choir_delay(state,j);
}
// Right shifts of negative values round down on every supported target
// (spectral.h asserts it); signed divisions would add a correction per sample.
// A delay moves by under a third of a frame per block, so the whole part of
// the position advances with the sample except at one frame it repeats or
// skips. Each stretch between those frames, and the end of the line, reads
// straight through; only the fraction is worked out per sample.
template<bool First>
inline void choir_singer(const TrackState& state,opxy::i32* wet,opxy::i32 delay,opxy::i32 step){
    opxy::u32 position=(state.write<<16)-static_cast<opxy::u32>(delay);
    const opxy::u32 advance=65536u-static_cast<opxy::u32>(step);
    for(unsigned left=opxy::block_frames;left;){
        const opxy::u32 fraction=position&65535u,index=(position>>16)&choir_mask;
        // Samples before the fraction leaves 0..65535: it moves by -step each.
        unsigned run=left;
        // The division is only needed in a block where it does leave.
        const opxy::i32 last=static_cast<opxy::i32>(fraction)-step*static_cast<opxy::i32>(left-1);
        if(last<0)run=fraction/static_cast<opxy::u32>(step)+1;
        else if(last>65535)run=(65535u-fraction)/static_cast<opxy::u32>(-step)+1;
        if(choir_frames-index<run)run=choir_frames-index;
        const opxy::i16* at=state.line+index;
        opxy::i32 a=*at++,part=static_cast<opxy::i32>(fraction);
        for(unsigned i=run;i;--i){
            const opxy::i32 b=*at++;
            const opxy::i32 value=a+(((b-a)*(part>>1))>>15);
            if(First)*wet=value;else *wet+=value;
            ++wet;a=b;part-=step;
        }
        position+=advance*run;left-=run;
    }
}
template<bool Settled>
inline void choir_mix(opxy::Output sum,const opxy::i32* left,const opxy::i32* right,opxy::i32 dry,opxy::i32 dry_step,opxy::i32 wet,opxy::i32 wet_step){
    // No saturation: the 16-bit line caps the singers at 1/53 of full scale,
    // less than the direct sound has given up at every Cast.
    // Gains ramp in Q15 with six more bits, one per sample of the block.
    opxy::i32 direct=(dry>>6)*65536,singers=wet>>6;
    for(unsigned i=0;i<opxy::block_frames;++i){
        if(!Settled){dry+=dry_step;wet+=wet_step;direct=(dry>>6)*65536;singers=wet>>6;}
        sum[2*i]=opxy::q31::multiply(sum[2*i],direct)+((left[i]*singers)>>5);
        sum[2*i+1]=opxy::q31::multiply(sum[2*i+1],direct)+((right[i]*singers)>>5);
    }
}
inline void track_process(TrackState& state,Shared&,opxy::u32,opxy::Output sum,opxy::Parameters parameters,opxy::u32){
    // The voices arrive about 48 dB down, so ten bits less still holds eight
    // full voices in 16 bits, 72 dB above the line's own step. Halving both
    // sides first leaves room to round.
    opxy::i16* const line=state.line+state.write;
    for(unsigned i=0;i<opxy::block_frames;++i){
        const opxy::i32 value=((sum[2*i]>>2)+(sum[2*i+1]>>2)+256)>>9;
        line[i]=static_cast<opxy::i16>(value>32767?32767:value<-32768?-32768:value);
    }
    // One sample past the end repeats the first, so a reader never wraps between two.
    state.line[choir_frames]=state.line[0];
    const opxy::i32 before=state.mix,goal=effort_value(parameters[2]);
    opxy::i32 move=(goal-before)/16;
    if(!move&&goal!=before)move=goal>before?1:-1;
    const opxy::i32 mix=before+move;
    state.slow+=choir_slow_rate;state.fast+=choir_fast_rate;
    if(before||mix){
        opxy::i32 wet[2][opxy::block_frames];
        for(unsigned j=0;j<choir_singers;++j){
            const opxy::i32 delay=choir_delay(state,j);
            if(j&1)choir_singer<false>(state,wet[j>>1],state.delay[j],(delay-state.delay[j])/64);
            else choir_singer<true>(state,wet[j>>1],state.delay[j],(delay-state.delay[j])/64);
            state.delay[j]=delay;
        }
        // Near-constant power: direct 1 to 0.58, each singer 0 to 0.6.
        const auto dry_at=[](opxy::i32 m){return 32767-m*13763/32768;};
        const auto wet_at=[](opxy::i32 m){return m*(65536-m)/32768*19661/32768;};
        const opxy::i32 dry=dry_at(before),level=wet_at(before);
        if(before==mix)choir_mix<true>(sum,wet[0],wet[1],dry*64,0,level*64,0);
        else choir_mix<false>(sum,wet[0],wet[1],dry*64,dry_at(mix)-dry,level*64,wet_at(mix)-level);
    }else for(unsigned j=0;j<choir_singers;++j)state.delay[j]=choir_delay(state,j);
    state.mix=mix;
    state.write=(state.write+opxy::block_frames)&choir_mask;
}
}
