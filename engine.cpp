#include "core.h"
#include "spectral.h"
#include "effort.h"
#include "expression.h"
#include "choir.h"
namespace troupe {
using opxy::u32;
using opxy::i32;
inline i32 bound(i32 x,i32 lo,i32 hi){return x<lo?lo:x>hi?hi:x;}
inline u32 random_word(u32& x){x^=x<<13;x^=x>>17;x^=x<<5;return x;}
// Signed division by 2^Bits, rounded toward zero as `/` does, without the
// sign branch the device compiler emits: audio signs defeat its prediction.
template<unsigned Bits>
inline i32 part(i32 value){return (value+static_cast<i32>(static_cast<u32>(value>>31)>>(32-Bits)))>>Bits;}
inline i32 blend15(i32 a,i32 b,i32 t){return a+part<15>((b-a)*t);}
inline bool same_key(const WaveKey& a,const WaveKey& b){return a.type==b.type&&a.pitch==b.pitch&&a.pitch_mix==b.pitch_mix&&a.vowel==b.vowel&&a.vowel_mix==b.vowel_mix;}
// Shape the path between authored vowels at block rate. This convex mapping
// preserves all five anchors and the phase-coherent bank's peak/DC bounds.
inline i32 vowel_curve(i32 amount){
    if(amount==0||amount==32768)return amount;
    const i32 smooth=(amount*amount/32768)*(98304-2*amount)/32768;
    return amount+(smooth-amount)*7/20;
}
inline WaveKey key_for(opxy::Parameters parameters,u32 increment){
    // High bits encode a 1/256 Cast amount in the immutable cache key.
    WaveKey key={voice_type(parameters[1]) | (static_cast<u32>(effort_value(parameters[2])/128)<<8),0,0,0,0};
    const u32 coarse=increment>>9;
    // Fixed five comparisons for the 29 pitch anchors.
    u32 lo=0,hi=28;
    for(unsigned step=0;step<5;++step){
        const u32 middle=(lo+hi+1)/2;
        if(coarse>=(bank_pitch[middle]>>9))lo=middle;else hi=middle?middle-1:0;
    }
    key.pitch=lo;
    if(lo<28&&coarse>(bank_pitch[lo]>>9))
        key.pitch_mix=(coarse-(bank_pitch[lo]>>9))*256u/((bank_pitch[lo+1]>>9)-(bank_pitch[lo]>>9));
    const u32 position=static_cast<u32>(effort_value(parameters[0]))*4;
    key.vowel=position>>15;key.vowel_mix=vowel_curve(static_cast<i32>(position&32767));
    if(key.vowel>=4){key.vowel=4;key.vowel_mix=0;}
    return key;
}
inline void begin_sound(RenderVoice& state,u32 owner){
    state.random=0x91e10da5u^(owner*0x9e3779b9u);if(!state.random)state.random=1;
    state.phase[0]=random_word(state.random);state.gains[0]=0;
    // Preserve the two removed phase draws before the lead's expression draws.
    random_word(state.random);random_word(state.random);
    state.initialized=state.building=state.cursor=state.fade=state.age=state.cached_build=0;
    state.active=2;state.lowpass=state.effort=0;
    state.attack_phase=state.attack_step=state.vibrato_wait=state.vibrato_envelope=state.vibrato_fade_step=0;
    state.vibrato_depth=0;state.air_low=state.air_floor=state.air_gain=0;
    state.vibrato_phase[0]=random_word(state.random);
    state.drift_wait[0]=128+(random_word(state.random)&255);
    state.drift[0]=state.drift_target[0]=state.pitch_offset[0]=0;
    for(unsigned j=0;j<2;++j){
        random_word(state.random); // Removed companion vibrato-phase seed.
        state.companion_drift_wait[j]=128+(random_word(state.random)&255);
    }
}
inline i32 sample(const opxy::i16* table,u32 phase){
    const u32 index=phase>>24;
    // Every table repeats its first sample after its last.
    const i32 a=table[index],b=table[index+1];
    return a+part<8>((b-a)*static_cast<i32>((phase>>16)&255));
}
// True when every sample's pitch is above silence and within the tables, as
// in all but extreme blocks: the loops then need no check of their own.
inline bool ordinary_pitch(opxy::Pitch pitch){
    const i32 top=static_cast<i32>(bank_pitch[28]);
    i32 outside=0;
    for(unsigned i=0;i<64;++i){
        const i32 value=static_cast<i32>(pitch[i]);
        outside|=(value-1)|(top-value);
    }
    return outside>=0;
}
// The common block: a finished wave under an ordinary pitch, at full gain
// but for a note's first block.
template<bool Unity>
inline void steady_oscillator(i32* mixed,const opxy::i16* table,u32& phase,i32 gain,i32 gain_step,i32 offset,i32 offset_step,opxy::Pitch pitch){
    u32 at=phase;
    for(unsigned i=0;i<64;++i){
        i32 value=sample(table,at);
        if(!Unity){gain+=gain_step;value=part<15>(value*gain);}
        offset+=offset_step;
        at+=pitch[i]+static_cast<u32>(offset);
        mixed[i]=value;
    }
    phase=at;
}
// A morph at full gain under an ordinary pitch.
inline void fading_oscillator(i32* mixed,const opxy::i16* from,const opxy::i16* to,u32& phase,i32 offset,i32 offset_step,opxy::Pitch pitch,u32 fade){
    u32 at=phase;
    i32 amount=static_cast<i32>(fade)*256;
    for(unsigned i=0;i<64;++i){
        const u32 index=at>>24;
        const i32 fraction=static_cast<i32>((at>>16)&255);
        const opxy::i16* const old=from+index;
        const opxy::i16* const next=to+index;
        const i32 a=old[0]+part<8>((old[1]-old[0])*fraction);
        const i32 b=next[0]+part<8>((next[1]-next[0])*fraction);
        mixed[i]=blend15(a,b,amount);
        amount+=256;
        offset+=offset_step;
        at+=pitch[i]+static_cast<u32>(offset);
    }
    phase=at;
}
inline bool cached_prepared(PreparedCache* cache,const WaveKey& key,opxy::i16* output){
    if(!cache)return false;
    for(unsigned slot=0;slot<cache->count;++slot)if(same_key(cache->keys[slot],key)){
        for(unsigned i=0;i<256;++i)output[i]=cache->waves[slot][i];
        return true;
    }
    return false;
}
inline void remember_prepared(PreparedCache* cache,const WaveKey& key,const opxy::i16* input){
    if(!cache)return;
    for(unsigned slot=0;slot<cache->count;++slot)if(same_key(cache->keys[slot],key))return;
    const unsigned slot=cache->next;cache->next=(slot+1)&63;
    for(unsigned i=0;i<256;++i)cache->waves[slot][i]=input[i];
    cache->keys[slot]=key;
    if(cache->count<64)++cache->count;
}
// Exact signed division by ten for the sine interpolator's [-32767,32767]
// range. Its positive reciprocal product fits i32. The pinned native compiler
// otherwise calls software division for every cold-start oscillator sample.
inline i32 quiet_fundamental(i32 value){
    return part<18>(value*26215);
}
// A new note's first callbacks, before its anchor wave is ready. The division
// by ten also covers the gain ramp: a full gain leaves the value as it is.
inline void quiet_oscillator(i32* mixed,u32& phase,i32 gain,i32 gain_step,i32 offset,i32 offset_step,opxy::Pitch pitch){
    u32 at=phase;
    for(unsigned i=0;i<64;++i){
        gain+=gain_step;
        mixed[i]=part<15>(quiet_fundamental(sample(sine,at))*gain);
        offset+=offset_step;
        at+=pitch[i]+static_cast<u32>(offset);
    }
    phase=at;
}
// Preserve the approved linear crossfade, quiet startup and upper fallback.
inline void transition_oscillator(i32* mixed,const opxy::i16* from,const opxy::i16* to,u32& phase,
                                 i32 gain,i32 gain_step,i32 offset,i32 offset_step,opxy::Pitch pitch,
                                 bool fading,u32 fade,bool unity){
    for(unsigned i=0;i<64;++i){
        gain+=gain_step;
        i32 value=from?sample(from,phase):quiet_fundamental(sample(sine,phase));
        if(fading)value=blend15(value,sample(to,phase),static_cast<i32>(fade+i)*256);
        const i32 contribution=unity?value:part<15>(value*gain);
        offset+=offset_step;
        phase+=pitch[i]+static_cast<u32>(offset);
        mixed[i]=pitch[i]>bank_pitch[28]?sample(sine,phase)/4:contribution;
    }
}
// The oscillators read one sample past a wave's end; it repeats the first.
inline void close_table(opxy::i16* table){table[256]=table[0];}
// A new note starts from its nearest lower lead anchor, exactly as the bank
// renderer did: at once when that wave was heard before, otherwise after a
// quiet fundamental carries the onset for the four callbacks its preparation
// is spread across. The exact pitch/vowel/Cast wave then follows as a morph,
// like every later control or pitch change: prepared within sixteen
// callbacks and published at the sixteenth. Work per callback is bounded by
// the budgets in spectral.h, which the heaviest wave fits.
inline void update_table(RenderVoice& state,const WaveKey& wanted,PreparedCache* prepared=nullptr){
    if(!state.initialized){
        state.current=wanted;state.current.type&=255;state.current.pitch_mix=state.current.vowel_mix=0;
        state.initialized=1;
        if(cached_prepared(prepared,state.current,state.tables[0])){close_table(state.tables[0]);state.active=0;}
        else{
            state.target=state.current;state.cursor=0;state.building=1;state.active=2;state.cached_build=0;
            build_begin(state);
        }
    }
    if(!state.building&&!state.fade&&!same_key(state.current,wanted)){
        state.target=wanted;state.cursor=0;state.building=1;
        const unsigned destination=state.active==0?1:0;
        state.cached_build=cached_prepared(prepared,state.target,state.tables[destination])?1:0;
        if(!state.cached_build)build_begin(state);
    }
    if(state.building){
        const u32 destination=state.active==0?1:0;
        const bool cold=state.active==2;
        if(!state.cached_build&&build_step(state,state.target,state.tables[destination],cold?build_cold_points:build_morph_points)){
            state.cached_build=1;
            remember_prepared(prepared,state.target,state.tables[destination]);
        }
        if(state.cursor<256)state.cursor+=cold?64:16;
        if(state.cached_build&&state.cursor==256){close_table(state.tables[destination]);state.building=0;state.fade=1;}
    }
}
inline i32 attack_curve(u32 phase){
    const i32 t=static_cast<i32>(phase);
    return (t*t/32768)*(98304-2*t)/32768;
}
inline i32 air_envelope(u32 phase){
    const i32 lead=attack_curve(phase<8192?phase*4:32768);
    return lead*(49152-attack_curve(phase)/2)/32768;
}
// Products stay within signed 32 bits even for the full unsigned pitch input.
inline i32 pitch_delta(u32 pitch,i32 tuning){
    return static_cast<i32>(pitch>>16)*tuning+static_cast<i32>(pitch&65535)*tuning/65536;
}
// Only the audible lead needs drift smoothing, vibrato lookup and tuning.
// Keep the removed companions' random draw times so lead drift and aspiration
// remain sample-exact, including long notes and interrupted control changes.
inline i32 update_expression(RenderVoice& state,const CharacterExpression& character){
    if(state.vibrato_wait)--state.vibrato_wait;
    else state.vibrato_envelope=static_cast<u32>(bound(static_cast<i32>(state.vibrato_envelope+state.vibrato_fade_step),0,32768));
    state.vibrato_depth+=(character.vibrato_depth-state.vibrato_depth)/8;
    const i32 depth=state.vibrato_depth*static_cast<i32>(state.vibrato_envelope)/32768;
    if(state.drift_wait[0])--state.drift_wait[0];
    else{
        state.drift_target[0]=(static_cast<i32>(random_word(state.random)&127)-64)*256;
        state.drift_wait[0]=256+(random_word(state.random)&255);
    }
    state.drift[0]+=(state.drift_target[0]-state.drift[0])/128;
    const i32 vibrato=depth?sample(sine,state.vibrato_phase[0])*depth/32768:0;
    const i32 target=vibrato+state.drift[0]/256;
    state.vibrato_phase[0]+=character.vibrato_rate;
    for(unsigned j=0;j<2;++j){
        if(state.companion_drift_wait[j])--state.companion_drift_wait[j];
        else{
            random_word(state.random); // Removed companion drift target.
            state.companion_drift_wait[j]=256+(random_word(state.random)&255);
        }
    }
    return target;
}
// Completed onsets and unchanged output level are common in release tails.
// Select that exact identity case once per block, keeping its sample loop
// free of redundant envelope products and volume-ramp arithmetic.
template<bool Settled,bool Ordinary>
inline void output_pass(RenderVoice& state,opxy::Output output,opxy::Pitch pitch,const i32* mixed,i32 brightness,i32 air,
                        i32 volume_start,i32 volume_goal,i32 onset,i32 onset_step,i32 breath_onset,i32 breath_step){
    u32 random=state.random;
    i32 air_low=state.air_low,air_floor=state.air_floor,lowpass=state.lowpass;
    const i32 volume_delta=volume_goal-volume_start;
    // The ramp's sign is fixed for the block, so its rounding toward zero is too.
    i32 volume_numerator=volume_start*64+(volume_delta<0?63:0);
    for(unsigned i=0;i<64;++i){
        if(!Settled){volume_numerator+=volume_delta;onset+=onset_step;breath_onset+=breath_step;}
        const i32 volume=Settled?volume_start:volume_numerator>>6;
        const i32 white=(static_cast<i32>(random_word(random)&255)-128)*64;
        air_low+=part<1>(white-air_low);
        air_floor+=part<3>(air_low-air_floor);
        const i32 noise=part<13>((air_low-air_floor)*air);
        lowpass+=part<15>((mixed[i]-lowpass)*brightness);
        const i32 voiced=Settled?lowpass:part<15>(lowpass*onset);
        const i32 aspiration=Settled?noise:part<15>(noise*breath_onset);
        const i32 value=part<15>((voiced+aspiration)*volume);
        output[i]=!Ordinary&&(!pitch[i]||pitch[i]>=0x7c000000u)?0:bound(value,-12288,12288)*65536;
    }
    state.random=random;state.air_low=air_low;state.air_floor=air_floor;state.lowpass=lowpass;
}
inline void render_sound(RenderVoice& state,opxy::Output output,opxy::Parameters parameters,opxy::Pitch pitch,PreparedCache* prepared=nullptr){
    const WaveKey wanted=key_for(parameters,pitch[0]);
    const CharacterExpression& character=character_expression[wanted.type&255];
    const bool fresh=!state.initialized;
    if(fresh){
        state.attack_step=character.attack_step;
        state.vibrato_wait=character.vibrato_delay;
        state.vibrato_fade_step=character.vibrato_fade_step;
        state.vibrato_depth=character.vibrato_depth;
    }
    update_table(state,wanted,prepared);
    const opxy::i16* from=state.active<2?state.tables[state.active]:nullptr;
    const u32 destination=state.active==0?1:0;
    const opxy::i16* to=state.tables[destination];
    const bool fading=state.fade!=0;
    const i32 previous_effort=state.effort;
    const i32 gain=state.gains[0],gain_step=(32768-gain)/64;
    state.effort+=(effort_value(parameters[3])-state.effort)/8;
    // Keep the authored Effort response while preventing its fixed low-pass
    // corner from swallowing upper-register fundamentals. Unity is stable.
    const i32 brightness=bound(10000+state.effort*22000/32768,
                               static_cast<i32>(pitch[0]>>12)>32768?32768:static_cast<i32>(pitch[0]>>12),32768);
    if(fresh)state.air_gain=character_air[wanted.type&255];
    else state.air_gain+=(character_air[wanted.type&255]-state.air_gain)/8;
    const i32 air=(32768-state.effort)/512*state.air_gain/256;
    // Preserve the approved solo level; no extra-layer compensation.
    const i32 level=46341;
    const i32 volume_goal=(26000+state.effort/4)*level/32768;
    const i32 volume_start=(26000+previous_effort/4)*46341/32768;
    const i32 offset_goal=pitch_delta(pitch[0],update_expression(state,character));
    const i32 offset=fresh?offset_goal:state.pitch_offset[0];
    const i32 offset_step=(offset_goal-offset)/64;
    const u32 next_attack=static_cast<u32>(bound(static_cast<i32>(state.attack_phase+state.attack_step),0,32768));
    i32 onset=attack_curve(state.attack_phase);
    const i32 onset_step=(attack_curve(next_attack)-onset)/64;
    i32 breath_onset=air_envelope(state.attack_phase);
    const i32 breath_step=(air_envelope(next_attack)-breath_onset)/64;
    i32 mixed[64];
    u32 phase=state.phase[0];
    const bool unity=gain==32768&&gain_step==0;
    const bool ordinary=ordinary_pitch(pitch);
    if(ordinary&&from&&!fading){
        if(unity)steady_oscillator<true>(mixed,from,phase,gain,gain_step,offset,offset_step,pitch);
        else steady_oscillator<false>(mixed,from,phase,gain,gain_step,offset,offset_step,pitch);
    }else if(ordinary&&from&&unity)fading_oscillator(mixed,from,to,phase,offset,offset_step,pitch,state.fade);
    else if(ordinary&&!from&&!fading)quiet_oscillator(mixed,phase,gain,gain_step,offset,offset_step,pitch);
    else transition_oscillator(mixed,from,to,phase,gain,gain_step,offset,offset_step,pitch,fading,state.fade,unity);
    state.phase[0]=phase;
    const bool settled=state.attack_phase==32768&&volume_start==volume_goal;
    if(settled&&ordinary)
        output_pass<true,true>(state,output,pitch,mixed,brightness,air,volume_start,volume_goal,onset,onset_step,breath_onset,breath_step);
    else if(ordinary)
        output_pass<false,true>(state,output,pitch,mixed,brightness,air,volume_start,volume_goal,onset,onset_step,breath_onset,breath_step);
    else output_pass<false,false>(state,output,pitch,mixed,brightness,air,volume_start,volume_goal,onset,onset_step,breath_onset,breath_step);
    state.attack_phase=next_attack;
    if(state.age<0x7fffffbfu)state.age+=64;
    state.pitch_offset[0]=offset_goal;state.gains[0]=32768;
    if(fading){
        state.fade+=64;
        if(state.fade>=129){state.active=destination;state.current=state.target;state.fade=0;}
    }
}
inline void destroy(Voice& voice,Shared& shared,u32 owner){
    shared.voices.release(owner,voice.lease);voice.lease=0;
    voice.last_sample=voice.handoff_sample=0;voice.handoff_remaining=0;
}
inline void initialize(Voice& voice,Shared& shared,u32 owner){
    destroy(voice,shared,owner);voice.lease=shared.voices.acquire(owner,0);
    RenderVoice* state=shared.voices.get(owner,voice.lease);if(state)begin_sound(*state,owner);
}
inline void start(Voice& voice,Shared& shared,u32 owner){
    // Stock owns note retrigger/envelope timing. A new note retains its exact
    // original vocal onset, including when this handle used to carry a tail.
    voice.last_sample=voice.handoff_sample=0;voice.handoff_remaining=0;
    voice.lease=shared.voices.acquire(owner,voice.lease);
    RenderVoice* state=shared.voices.get(owner,voice.lease);if(state)begin_sound(*state,owner);
}
inline void render(Voice& voice,Shared& shared,u32 owner,opxy::Output output,opxy::Parameters parameters,opxy::Pitch pitch){
    RenderVoice* state=shared.voices.get(owner,voice.lease);
    if(state)render_sound(*state,output,parameters,pitch,&shared.prepared);
    else{
        if(voice.lease){
            voice.handoff_sample=voice.last_sample;
            voice.handoff_remaining=voice.last_sample?128:0;
            voice.lease=0;
        }
        for(unsigned i=0;i<64;++i)output[i]=0;
    }
    if(voice.handoff_remaining){
        for(unsigned i=0;i<64;++i){
            const i32 remaining=static_cast<i32>(voice.handoff_remaining);
            const i32 current=output[i]/65536;
            const i32 value=(voice.handoff_sample*remaining+current*(128-remaining))/128;
            output[i]=(!pitch[i]||pitch[i]>=0x7c000000u)?0:value*65536;
            if(voice.handoff_remaining)--voice.handoff_remaining;
        }
    }
    voice.last_sample=output[63]/65536;
}
}
