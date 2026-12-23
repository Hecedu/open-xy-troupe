#pragma once
#include "core.h"
#include "sine.h"
#include "cast_members.h"
#include <opxy/math/Q15.hpp>
namespace troupe {
// Every authored wave is its harmonic magnitudes times one phase guide per
// character, and Cast is a fixed mix of five characters' magnitudes in the
// lead's guide. The engine therefore stores only magnitudes, as eight-bit
// square-root steps, and prepares a note's wave in three bounded stages:
// weighted harmonic sums, the guide's rotation into a 128-bin spectrum, and
// a 128-point complex inverse FFT run in place in the destination table,
// whose interleaved real/imaginary output is the 256-sample wave.
// tools/spectral_model.py mirrors every operation here.
#include "spectral_data.h"
// Phase increments of the 29 authored pitch anchors, a quarter octave apart.
const opxy::u32 bank_pitch[29]={3185014,3787642,4504291,5356535,6370029,7575284,9008582,10713070,12740059,15150569,18017164,21426140,25480118,30301138,36034329,42852281,50960237,60602277,72068659,85704562,101920475,121204555,144137319,171409125,203840951,242409110,288274638,342818251,407681903};
// Right shifts of negative values round toward minus infinity on every
// supported target; the rounding constants below rely on it.
static_assert((-3>>1)==-2,"Arithmetic signed right shift required");
// The transform works on complex values as pairs of 16-bit halves in one word,
// real part low, so a table under construction must be word aligned.
typedef opxy::u32 __attribute__((may_alias)) Pair;
typedef opxy::i16 __attribute__((vector_size(4))) Halves;
// Wrapping sums and differences of both halves; nothing in the transform
// leaves 16 bits (tests/spectral.cpp).
inline Halves halves(opxy::u32 pair){return reinterpret_cast<Halves>(pair);}
inline opxy::u32 word(Halves pair){return reinterpret_cast<opxy::u32>(pair);}
// What the streams of one key have in common.
struct StreamWeights { opxy::u32 corner[4], group[2], table; };
inline StreamWeights stream_weights(const WaveKey& key){
    const opxy::u32 amount=(key.type>>8)*128,companion=(amount*9830+32768)>>16;
    const opxy::u32 pitch=key.pitch_mix*128,vowel=key.vowel_mix,both=(pitch*vowel+16384)>>15;
    const StreamWeights weights={{32768-pitch-vowel+both,vowel-both,pitch-both,both},{32768-4*companion,companion},key.pitch*5+key.vowel};
    return weights;
}
// One pitch/vowel corner of one Cast member. Zero gain means no contribution;
// corner tables beyond the last anchor are never addressed with weight.
inline opxy::u32 stream_gain(const WaveKey& key,const StreamWeights& weights,unsigned index,unsigned& table){
    const opxy::u32 group=weights.group[index>>2?1:0],corner=weights.corner[index&3];
    if(!group||!corner)return 0;
    const opxy::u32 weight=(group*corner+16384)>>15;
    table=cast_members[key.type&255][index>>2]*145+weights.table+((index>>1)&1)*5+(index&1);
    return (spectral_wave[table][1]*weight+16384)>>15;
}
// step^2 * gain keeps every weighted sum below 2^31 (checked by the generator).
inline unsigned accumulate(opxy::i32* spectrum,unsigned table,opxy::u32 gain){
    const opxy::u8* steps=spectral_bytes+spectral_wave[table][0];
    const unsigned count=spectral_wave[table][2];
    for(unsigned h=0;h<count;++h){
        // Both products fit 16 by 16 bits, which the device multiplies at once.
        const opxy::u16 square=static_cast<opxy::u16>(static_cast<opxy::u32>(steps[h])*steps[h]);
        spectrum[h]+=static_cast<opxy::i32>(static_cast<opxy::u32>(square)*static_cast<opxy::u16>(gain));
    }
    return count;
}
// Harmonic h+1 feeds two bins of the half-size spectrum, already bit-reversed.
// From here waves are held at 15/4 of their authored amplitude, the most that
// keeps every step of the transform within 16 bits (the twists carry the
// 15/16), so its rounding stays well under what the magnitudes' own steps cost.
inline void rotate(const opxy::i32* spectrum,opxy::i16* z,unsigned type,unsigned from,unsigned to){
    const Pair* twist=reinterpret_cast<const Pair*>(spectral_twist[type][from]);
    const opxy::u8* bin=spectral_bin[from];
    for(unsigned h=from;h<to;++h){
        const opxy::i16 a=static_cast<opxy::i16>((spectrum[h]+65536)>>17);
        Pair* const first=reinterpret_cast<Pair*>(z+*bin++);
        Pair* const second=reinterpret_cast<Pair*>(z+*bin++);
        *first=word(halves(*first)+halves(opxy::q15::multiply_pair(*twist++,a)));
        *second=word(halves(*second)+halves(opxy::q15::multiply_pair(*twist++,a)));
    }
}
// j times a complex pair.
inline opxy::u32 turned(opxy::u32 pair){
    return opxy::q15::pack(opxy::q15::subtract_wrapped(0,opxy::q15::high(pair)),opxy::q15::low(pair));
}
// The first two radix-2 passes use only the rotations 1 and j.
inline void first_passes(Pair* p,unsigned groups){
    for(;groups;--groups,p+=4){
        const Halves p0=halves(p[0]),p1=halves(p[1]),p2=halves(p[2]),p3=halves(p[3]);
        const Halves a=p0+p1,b=p0-p1,c=p2+p3,d=halves(turned(word(p2-p3)));
        p[0]=word(a+c);p[2]=word(a-c);p[1]=word(b+d);p[3]=word(b-d);
    }
}
// `run` butterflies between two halves of one group, from the turn at `turn`.
__attribute__((noinline)) void butterflies(Pair* a,unsigned half,const Pair* turn,unsigned run){
    Pair* b=a+half;
    for(;run;--run){
        const opxy::u32 value=*b,by=*turn++;
        const Halves turn_by=halves(opxy::q15::multiply_pair(value,opxy::q15::low(by)))+halves(turned(opxy::q15::multiply_pair(value,opxy::q15::high(by))));
        const Halves base=halves(*a);
        *a++=word(base+turn_by);*b++=word(base-turn_by);
    }
}
// The most harmonics any wave from this pitch anchor up holds.
const opxy::u8 harmonic_limit[29]={127,127,127,127,127,125,109,99,91,69,64,64,50,39,33,32,32,23,17,17,17,13,9,9,9,7,5,5,2};
// Preparation goes in pieces of known cost, in device cycles with the memory
// each one fetches. The worst block decides how many voices fit, so a callback
// takes whole pieces up to its budget: how long a wave takes depends on its
// harmonics, how much a callback does hardly ever.
const int cost_clear=350, cost_stream=260, cost_harmonic=10, cost_spread=1050, cost_rotate=60, cost_eighth=620, cost_join=360, cost_half=950;
// Each stage a callback works in fetches its own code and tables.
const int cost_resume=280;
const unsigned rotate_run=8;
// A note waiting for its first wave prepares it sooner than one that morphs.
const int cold_budget=2900, morph_budget=2600;
// A morph never takes fewer callbacks than this, prepared or not.
const unsigned morph_callbacks=16;
enum BuildStage : opxy::u32 { build_clear, build_streams, build_spread, build_rotate, build_eighths, build_joins, build_halves, build_done };
inline void build_begin(RenderVoice& state){state.build_stage=build_clear;state.build_position=state.build_harmonics=0;}
// Advance the preparation of `key` into `z`. The table is private scratch
// until this returns true.
__attribute__((noinline)) bool build_step(RenderVoice& state,const WaveKey& key,opxy::i16* z,int budget){
    Pair* const words=reinterpret_cast<Pair*>(z);
    int left=budget-cost_resume;
    // Whether the callback still takes a piece of this cost.
    const auto take=[&](int cost){
        if(cost>left&&left<budget-cost_resume)return false;
        left-=cost;
        return true;
    };
    const auto next=[&](BuildStage stage){state.build_stage=stage;state.build_position=0;left-=cost_resume;};
    opxy::u32 position=state.build_position;
    if(state.build_stage==build_clear){
        const unsigned most=harmonic_limit[key.pitch];
        for(unsigned i=0;i<most;++i)state.spectrum[i]=0;
        left-=cost_clear;
        next(build_streams);
    }
    if(state.build_stage==build_streams){
        const unsigned streams=key.type>>8?20:4;
        const StreamWeights weights=stream_weights(key);
        for(;position<streams;++position){
            unsigned table=0;
            const opxy::u32 gain=stream_gain(key,weights,position,table);
            if(!gain){left-=cost_stream/8;continue;}
            const int cost=cost_stream+cost_harmonic*spectral_wave[table][2];
            if(!take(cost)){state.build_position=position;return false;}
            const unsigned count=accumulate(state.spectrum,table,gain);
            if(count>state.build_harmonics)state.build_harmonics=count;
        }
        next(build_spread);position=0;
    }
    if(state.build_stage==build_spread){
        if(!take(cost_spread))return false;
        for(unsigned i=0;i<128;++i)words[i]=0;
        next(build_rotate);
    }
    if(state.build_stage==build_rotate){
        while(position<state.build_harmonics){
            unsigned to=position+rotate_run;
            if(to>state.build_harmonics)to=state.build_harmonics;
            if(!take(cost_rotate*static_cast<int>(to-position))){state.build_position=position;return false;}
            rotate(state.spectrum,z,key.type&255,position,to);
            position=to;
        }
        next(build_eighths);position=0;
    }
    // The transform's first four passes stay inside an eighth of the table, so
    // each eighth goes through all four before the next: the device fetches it
    // once. Three more passes join the eighths.
    const Pair* const turns=reinterpret_cast<const Pair*>(spectral_turn);
    if(state.build_stage==build_eighths){
        for(;position<8;++position){
            if(!take(cost_eighth)){state.build_position=position;return false;}
            Pair* const eighth=words+16*position;
            first_passes(eighth,4);
            butterflies(eighth,4,turns,4);butterflies(eighth+8,4,turns,4);
            butterflies(eighth,8,turns+4,8);
        }
        next(build_joins);position=0;
    }
    if(state.build_stage==build_joins){
        for(;position<4;++position){
            if(!take(cost_join)){state.build_position=position;return false;}
            butterflies(words+32*position,16,turns+12,16);
        }
        next(build_halves);position=0;
    }
    if(state.build_stage==build_halves){
        for(;position<4;++position){
            if(!take(cost_half)){state.build_position=position;return false;}
            if(position<2)butterflies(words+64*position,32,turns+28,32);
            else butterflies(words+32*(position-2),64,turns+60+32*(position-2),32);
        }
        next(build_done);
    }
    return true;
}
// Whole preparation at once: offline checks and tools only.
inline void build_wave(RenderVoice& state,const WaveKey& key,opxy::i16* z){
    build_begin(state);
    while(!build_step(state,key,z,1<<20)){}
}
}
