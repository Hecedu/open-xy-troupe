#pragma once
#include "core.h"
#include "sine.h"
#include "cast_members.h"
#include <opxy/q15.hpp>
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
const unsigned build_done=8;
// The transform works on complex values as pairs of 16-bit halves in one word,
// real part low, so a table under construction must be word aligned.
typedef opxy::u32 __attribute__((may_alias)) Pair;
typedef opxy::i16 __attribute__((vector_size(4))) Halves;
// Wrapping sums and differences of both halves; nothing in the transform
// leaves 16 bits (tests/spectral.cpp).
inline Halves halves(opxy::u32 pair){return reinterpret_cast<Halves>(pair);}
inline opxy::u32 word(Halves pair){return reinterpret_cast<opxy::u32>(pair);}
// Work in units of about four device instructions, by step.
const unsigned work_harmonic=3, work_stream=8, work_rotate=6, work_first=7, work_butterfly=5, work_clear=70, work_fade=304;
// One pitch/vowel corner of one Cast member. Zero gain means no contribution;
// corner tables beyond the last anchor are never addressed with weight.
inline opxy::u32 stream_gain(const WaveKey& key,unsigned index,unsigned& table){
    const opxy::u32 amount=(key.type>>8)*128;
    const opxy::u32 companion=(amount*9830+32768)>>16;
    const opxy::u32 group=index>>2?companion:32768-4*companion;
    const opxy::u32 pitch=key.pitch_mix*128,vowel=key.vowel_mix,both=(pitch*vowel+16384)>>15;
    const unsigned corner_index=index&3;
    const opxy::u32 corner=corner_index==0?32768-pitch-vowel+both:corner_index==1?vowel-both:corner_index==2?pitch-both:both;
    if(!group||!corner)return 0;
    const opxy::u32 weight=(group*corner+16384)>>15;
    table=(cast_members[key.type&255][index>>2]*29+key.pitch+(corner_index>>1))*5+key.vowel+(corner_index&1);
    return (spectral_gain[table]*weight+16384)>>15;
}
// step^2 * gain keeps every weighted sum below 2^31 (checked by the generator).
inline unsigned accumulate(opxy::i32* spectrum,unsigned table,opxy::u32 gain){
    const opxy::u8* steps=spectral_bytes+spectral_offset[table];
    const unsigned count=spectral_count[table];
    for(unsigned h=0;h<count;++h){
        const opxy::u32 step=steps[h];
        spectrum[h]+=static_cast<opxy::i32>(step*step*gain);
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
inline void first_passes(opxy::i16* z,unsigned from,unsigned to){
    Pair* p=reinterpret_cast<Pair*>(z)+4*from;
    for(unsigned n=from;n<to;++n,p+=4){
        const Halves p0=halves(p[0]),p1=halves(p[1]),p2=halves(p[2]),p3=halves(p[3]);
        const Halves a=p0+p1,b=p0-p1,c=p2+p3,d=halves(turned(word(p2-p3)));
        p[0]=word(a+c);p[2]=word(a-c);p[1]=word(b+d);p[3]=word(b-d);
    }
}
// Butterflies [from,to) of one pass, counted group by group. half = 1<<pass.
inline void butterflies(opxy::i16* z,unsigned pass,unsigned from,unsigned to){
    const unsigned half=1u<<pass,step=128u>>pass;
    while(from<to){
        const unsigned column=from&(half-1);
        unsigned run=half-column;
        if(run>to-from)run=to-from;
        Pair* a=reinterpret_cast<Pair*>(z)+((from>>pass)<<(pass+1))+column;
        Pair* b=a+half;
        const opxy::i16* sinus=sine+column*step;
        from+=run;
        for(;run;--run,sinus+=step){
            const opxy::u32 value=*b;
            const Halves turn=halves(opxy::q15::multiply_pair(value,sinus[64]))+halves(turned(opxy::q15::multiply_pair(value,sinus[0])));
            const Halves base=halves(*a);
            *a++=word(base+turn);*b++=word(base-turn);
        }
    }
}
// The most harmonics any wave from this pitch anchor up holds.
const opxy::u8 harmonic_limit[29]={127,127,127,127,127,125,109,99,91,69,64,64,50,39,33,32,32,23,17,17,17,13,9,9,9,7,5,5,2};
// Work per callback. A new note's anchor is ready by its sixth callback, 9 ms
// into its onset, and a morph by its sixteenth. The first callback of a new
// note already sets the note up, and the last one also starts the fade to the
// finished wave, so they prepare nothing and less: the worst block decides
// how many voices fit.
const unsigned cold_callbacks=6, morph_callbacks=16;
const unsigned cold_cursor=(256+cold_callbacks-1)/cold_callbacks, morph_cursor=256/morph_callbacks;
inline unsigned build_total(const WaveKey& key){
    const unsigned harmonics=harmonic_limit[key.pitch];
    const unsigned streams=key.type>>8?20:key.pitch_mix||key.vowel_mix?4:1;
    return 20*2+streams*(work_stream+work_harmonic*harmonics)+work_clear+work_rotate*harmonics+32*work_first+6*64*work_butterfly;
}
inline unsigned build_cold(const WaveKey& key){return build_total(key)*13/64+work_fade/5;}
inline unsigned build_morph(const WaveKey& key){return (build_total(key)+work_fade)/16+1;}
inline void build_begin(RenderVoice& state){
    state.build_stage=state.build_position=state.build_harmonics=0;
    for(unsigned i=0;i<128;++i)state.spectrum[i]=0;
}
// Advance the preparation of `key` into `z` by about `work` units, each step
// started finishing. The table is private scratch until this returns true.
inline bool build_step(RenderVoice& state,const WaveKey& key,opxy::i16* z,unsigned work){
    opxy::i32 left=static_cast<opxy::i32>(work);
    const auto share=[&](unsigned remaining,unsigned cost){
        const unsigned fits=(static_cast<unsigned>(left)+cost-1)/cost;
        const unsigned run=remaining<fits?remaining:fits;
        left-=static_cast<opxy::i32>(run*cost);
        return run;
    };
    if(state.build_stage==0){
        const unsigned streams=key.type>>8?20:4;
        while(state.build_position<streams){
            if(left<=0)return false;
            unsigned table=0;
            const opxy::u32 gain=stream_gain(key,state.build_position,table);
            left-=2;
            if(gain){
                const unsigned count=accumulate(state.spectrum,table,gain);
                if(count>state.build_harmonics)state.build_harmonics=count;
                left-=static_cast<opxy::i32>(work_stream+work_harmonic*count);
            }
            ++state.build_position;
        }
        if(left<=0)return false;
        Pair* const words=reinterpret_cast<Pair*>(z);
        for(unsigned i=0;i<128;++i)words[i]=0;
        left-=static_cast<opxy::i32>(work_clear);
        state.build_stage=1;state.build_position=0;
    }
    if(state.build_stage==1){
        if(left<=0)return false;
        const unsigned run=share(state.build_harmonics-state.build_position,work_rotate);
        rotate(state.spectrum,z,key.type&255,state.build_position,state.build_position+run);
        state.build_position+=run;
        if(state.build_position<state.build_harmonics)return false;
        state.build_stage=2;state.build_position=0;
    }
    if(state.build_stage==2){
        if(left<=0)return false;
        const unsigned run=share(32-state.build_position,work_first);
        first_passes(z,state.build_position,state.build_position+run);
        state.build_position+=run;
        if(state.build_position<32)return false;
        state.build_stage=3;state.build_position=0;
    }
    while(state.build_stage<build_done){
        if(left<=0)return false;
        const unsigned run=share(64-state.build_position,work_butterfly);
        butterflies(z,state.build_stage-1,state.build_position,state.build_position+run);
        state.build_position+=run;
        if(state.build_position<64)return false;
        ++state.build_stage;state.build_position=0;
    }
    return true;
}
// Whole preparation at once: offline checks and tools only.
inline void build_wave(RenderVoice& state,const WaveKey& key,opxy::i16* z){
    build_begin(state);
    while(!build_step(state,key,z,1u<<20)){}
}
}
