#pragma once
#include "core.h"
#include "sine.h"
#include "cast_members.h"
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
// Work per callback, in points: one stored harmonic read is one point; one
// rotated harmonic, one butterfly, or one four-point group of the two
// multiplier-free first passes is four. A lead anchor is at most 2,085 points
// and the heaviest wave (a low note between anchors under Cast) 4,456, so a
// new note's anchor is ready within four callbacks and a morph within sixteen.
const unsigned build_cold_points=530, build_morph_points=280;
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
inline void rotate(const opxy::i32* spectrum,opxy::i16* z,unsigned type,unsigned from,unsigned to){
    for(unsigned h=from;h<to;++h){
        const opxy::i32 a=(spectrum[h]+32768)>>16;
        const opxy::i16* twist=spectral_twist[type][h];
        opxy::i16* first=z+spectral_bin[h][0];
        opxy::i16* second=z+spectral_bin[h][1];
        first[0]=static_cast<opxy::i16>(first[0]+((a*twist[0]+131072)>>18));
        first[1]=static_cast<opxy::i16>(first[1]+((a*twist[1]+131072)>>18));
        second[0]=static_cast<opxy::i16>(second[0]+((a*twist[2]+131072)>>18));
        second[1]=static_cast<opxy::i16>(second[1]+((a*twist[3]+131072)>>18));
    }
}
// The first two radix-2 passes use only the rotations 1 and j.
inline void first_passes(opxy::i16* z,unsigned from,unsigned to){
    for(opxy::i16* p=z+8*from;p!=z+8*to;p+=8){
        const opxy::i32 ar=p[0]+p[2],ai=p[1]+p[3],br=p[0]-p[2],bi=p[1]-p[3];
        const opxy::i32 cr=p[4]+p[6],ci=p[5]+p[7],dr=p[4]-p[6],di=p[5]-p[7];
        p[0]=static_cast<opxy::i16>(ar+cr);p[1]=static_cast<opxy::i16>(ai+ci);
        p[4]=static_cast<opxy::i16>(ar-cr);p[5]=static_cast<opxy::i16>(ai-ci);
        p[2]=static_cast<opxy::i16>(br-di);p[3]=static_cast<opxy::i16>(bi+dr);
        p[6]=static_cast<opxy::i16>(br+di);p[7]=static_cast<opxy::i16>(bi-dr);
    }
}
// Butterflies [from,to) of one pass, counted group by group. half = 1<<pass.
inline void butterflies(opxy::i16* z,unsigned pass,unsigned from,unsigned to){
    const unsigned half=1u<<pass,step=128u>>pass;
    while(from<to){
        const unsigned column=from&(half-1);
        unsigned run=half-column;
        if(run>to-from)run=to-from;
        opxy::i16* a=z+2*(((from>>pass)<<(pass+1))+column);
        opxy::i16* b=a+2*half;
        const opxy::i16* sinus=sine+column*step;
        from+=run;
        for(;run;--run,a+=2,b+=2,sinus+=step){
            const opxy::i32 c=sinus[64],s=sinus[0],br=b[0],bi=b[1];
            const opxy::i32 tr=(br*c-bi*s+16384)>>15,ti=(br*s+bi*c+16384)>>15;
            const opxy::i32 ar=a[0],ai=a[1];
            a[0]=static_cast<opxy::i16>(ar+tr);a[1]=static_cast<opxy::i16>(ai+ti);
            b[0]=static_cast<opxy::i16>(ar-tr);b[1]=static_cast<opxy::i16>(ai-ti);
        }
    }
}
inline void build_begin(RenderVoice& state){
    state.build_stage=state.build_position=state.build_harmonics=0;
    for(unsigned i=0;i<128;++i)state.spectrum[i]=0;
}
// Advance the preparation of `key` into `z` by at most about `points` of
// work. The table is private scratch until this returns true.
inline bool build_step(RenderVoice& state,const WaveKey& key,opxy::i16* z,unsigned points){
    if(state.build_stage==0){
        const unsigned streams=key.type>>8?20:4;
        while(state.build_position<streams&&points){
            unsigned table=0;
            const opxy::u32 gain=stream_gain(key,state.build_position,table);
            unsigned cost=2;
            if(gain){
                const unsigned count=accumulate(state.spectrum,table,gain);
                if(count>state.build_harmonics)state.build_harmonics=count;
                cost+=count;
            }
            points=points>cost?points-cost:0;
            ++state.build_position;
        }
        if(state.build_position<streams)return false;
        for(unsigned i=0;i<256;++i)z[i]=0;
        state.build_stage=1;state.build_position=0;
        points=points>40?points-40:0;
    }
    if(state.build_stage==1){
        unsigned run=state.build_harmonics-state.build_position;
        if(run>points>>2)run=points>>2;
        rotate(state.spectrum,z,key.type&255,state.build_position,state.build_position+run);
        state.build_position+=run;points-=run<<2;
        if(state.build_position<state.build_harmonics)return false;
        state.build_stage=2;state.build_position=0;
    }
    if(state.build_stage==2){
        unsigned run=32-state.build_position;
        if(run>points>>2)run=points>>2;
        first_passes(z,state.build_position,state.build_position+run);
        state.build_position+=run;points-=run<<2;
        if(state.build_position<32)return false;
        state.build_stage=3;state.build_position=0;
    }
    while(state.build_stage<build_done){
        unsigned run=64-state.build_position;
        if(run>points>>2)run=points>>2;
        butterflies(z,state.build_stage-1,state.build_position,state.build_position+run);
        state.build_position+=run;points-=run<<2;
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
