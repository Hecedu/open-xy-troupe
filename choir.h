#pragma once
#include <opxy/audio.hpp>
#include <opxy/q31.hpp>
#include <opxy/q15.hpp>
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
    return a+((b-a)*static_cast<opxy::i32>((phase>>12)&4095)>>12);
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
// Two line samples in one word, the earlier one low: the singers work on both
// at once, in the line's own 16 bits.
typedef opxy::u32 ChoirPair;
typedef opxy::i16 __attribute__((may_alias)) ChoirHalf; // Low half first on every supported target.
// A delay moves by under a third of a frame per block, so the whole part of
// the position advances with the sample except at one frame it repeats or
// skips. Each stretch between those frames, and the end of the line, reads
// straight through; only the fraction moves, by under 1/180 of a frame a
// sample, so the two samples of a pair share one. A pair that such a frame
// splits takes its halves from either side. Two singers saturate together at
// four coherent full voices; chords stay far below.
template<bool First>
inline void choir_singer(const TrackState& state,ChoirPair* wet,opxy::i32 delay,opxy::i32 step){
    opxy::u32 position=(state.write<<16)-static_cast<opxy::u32>(delay);
    const opxy::u32 advance=65536u-static_cast<opxy::u32>(step);
    const auto put=[&](ChoirPair pair){*wet=First?pair:opxy::q15::add_pair(*wet,pair);++wet;};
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
        opxy::i16 a=*at++;
        opxy::i32 part=static_cast<opxy::i32>(fraction);
        for(unsigned i=run>>1;i;--i){
            const opxy::i16 b=*at++,c=*at++,to=static_cast<opxy::i16>(part>>1);
            put(opxy::q15::add_pair(opxy::q15::multiply_pair(opxy::q15::pack(a,b),static_cast<opxy::i16>(32767-to)),
                                    opxy::q15::multiply_pair(opxy::q15::pack(b,c),to)));
            a=c;part-=2*step;
        }
        position+=advance*(run&~1u);left-=run&~1u;
        if(run&1){
            // One sample here, its partner from the next stretch.
            opxy::i16 half[2];
            for(unsigned n=0;n<2;++n){
                const opxy::i16* const from=state.line+((position>>16)&choir_mask);
                const opxy::i16 to=static_cast<opxy::i16>((position&65535u)>>1);
                half[n]=opxy::q15::add(opxy::q15::multiply(from[0],static_cast<opxy::i16>(32767-to)),opxy::q15::multiply(from[1],to));
                position+=advance;
            }
            put(opxy::q15::pack(half[0],half[1]));left-=2;
        }
    }
}
// What the line keeps of a stereo frame. The voices arrive about 48 dB down, so
// ten bits less still holds eight full voices in 16 bits, 72 dB above the
// line's own step.
inline opxy::i32 choir_input(opxy::i32 left,opxy::i32 right){
    return opxy::q15::saturate(((left>>2)+(right>>2))>>9);
}
// Writes the block to the line and mixes the singers into it, along the gains'
// ramps. No saturation: the 16-bit line caps the singers at 1/53 of full
// scale, less than the direct sound has given up at every Cast. Returns zero
// if the line took only silence.
inline opxy::i32 choir_mix(opxy::Output sum,opxy::i16* line,const ChoirHalf* left,const ChoirHalf* right,opxy::i32 dry,opxy::i32 dry_step,opxy::i32 wet,opxy::i32 wet_step){
    opxy::i32 written=0;
    for(unsigned i=0;i<opxy::block_frames;++i){
        const opxy::i32 l=sum[0],r=sum[1];
        const opxy::i32 value=choir_input(l,r);
        written|=value;*line++=static_cast<opxy::i16>(value);
        dry+=dry_step;wet+=wet_step;
        *sum++=opxy::q31::multiply(l,dry)+opxy::q31::multiply(*left++*65536,wet);
        *sum++=opxy::q31::multiply(r,dry)+opxy::q31::multiply(*right++*65536,wet);
    }
    return written;
}
// Cast glides a sixteenth of the way per block, and always arrives.
inline opxy::i32 choir_step(opxy::i32 mix,opxy::i32 goal){
    const opxy::i32 move=(goal-mix)/16;
    return mix+(move?move:goal>mix?1:goal<mix?-1:0);
}
inline void track_process(TrackState& state,Shared&,opxy::u32,opxy::Output sum,opxy::Parameters parameters,opxy::u32 voices){
    // Without a voice, and with nothing but silence left in the line, the
    // singers have nothing to repeat: only time moves on.
    if(!voices&&state.quiet>=choir_frames/opxy::block_frames){
        opxy::i32 heard=0;
        for(unsigned i=0;i<2*opxy::block_frames;++i)heard|=sum[i];
        if(!heard){
            const opxy::i32 mix=choir_step(state.mix,effort_value(parameters[2]));
            state.slow+=choir_slow_rate;state.fast+=choir_fast_rate;
            state.mix=mix;
            state.write=(state.write+opxy::block_frames)&choir_mask;
            state.quiet=choir_frames/opxy::block_frames+1; // The delays are out of date.
            return;
        }
    }
    if(state.quiet>choir_frames/opxy::block_frames)for(unsigned j=0;j<choir_singers;++j)state.delay[j]=choir_delay(state,j);
    const opxy::i32 before=state.mix,mix=choir_step(before,effort_value(parameters[2]));
    state.slow+=choir_slow_rate;state.fast+=choir_fast_rate;
    opxy::i32 written=0;
    opxy::i16* const line=state.line+state.write;
    if(before||mix){
        // Every delay is longer than a block, so the singers never need the
        // samples this block is about to write.
        ChoirPair wet[2][opxy::block_frames/2];
        for(unsigned j=0;j<choir_singers;++j){
            const opxy::i32 delay=choir_delay(state,j);
            if(j&1)choir_singer<false>(state,wet[j>>1],state.delay[j],(delay-state.delay[j])/64);
            else choir_singer<true>(state,wet[j>>1],state.delay[j],(delay-state.delay[j])/64);
            state.delay[j]=delay;
        }
        // Near-constant power: direct 1 to 0.58, each singer 0 to 0.6.
        const auto dry_at=[](opxy::i32 m){return (32767-m*13763/32768)*65536;};
        const auto wet_at=[](opxy::i32 m){return m*(65536-m)/32768*19661/32768*1024;};
        const opxy::i32 dry=dry_at(before),level=wet_at(before);
        written=choir_mix(sum,line,reinterpret_cast<const ChoirHalf*>(wet[0]),reinterpret_cast<const ChoirHalf*>(wet[1]),dry,(dry_at(mix)-dry)/64,level,(wet_at(mix)-level)/64);
    }else{
        for(unsigned j=0;j<choir_singers;++j)state.delay[j]=choir_delay(state,j);
        for(unsigned i=0;i<opxy::block_frames;++i){
            const opxy::i32 value=choir_input(sum[2*i],sum[2*i+1]);
            written|=value;line[i]=static_cast<opxy::i16>(value);
        }
    }
    // One sample past the end repeats the first, so a reader never wraps between two.
    state.line[choir_frames]=state.line[0];
    if(written)state.quiet=0;
    else if(state.quiet<choir_frames/opxy::block_frames)++state.quiet;
    else state.quiet=choir_frames/opxy::block_frames;
    state.mix=mix;
    state.write=(state.write+opxy::block_frames)&choir_mask;
}
}
