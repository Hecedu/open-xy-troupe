#include "core.h"
#include "spectral.h"
#include "effort.h"
#include "expression.h"
#include "choir.h"
#include <opxy/q31.hpp>
#include <opxy/q15.hpp>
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
    state.noise=state.random;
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
// Prepared waves are stored at 15/4 of their amplitude (spectral.h). Audio
// inside a block is held as i16 units times 2^15 * 15/16, so gains are single
// Q31 products and nothing needs rounding until the output word.
inline i32 fine_sample(const opxy::i16* table,u32 phase){
    const opxy::i16* const at=table+(phase>>24);
    const i32 a=at[0],b=at[1];
    return a*8192+opxy::q15::product(b-a,static_cast<i32>((phase<<8)>>19));
}
// True when every sample's pitch is above silence and within the tables, as
// in all but extreme blocks: the loops then need no check of their own.
inline bool ordinary_pitch(opxy::Pitch pitch){
    // Either difference turns negative for a pitch outside 1..limit.
    const u32 limit=bank_pitch[28];
    u32 outside=0;
    for(unsigned i=0;i<64;++i)outside|=(limit-pitch[i])|(pitch[i]-1u);
    return static_cast<i32>(outside)>=0;
}
// One wave, at full gain or along a gain ramp, alone or over what is there.
enum Gain { full_gain, ramped, ramped_over };
template<Gain Mode>
inline void play_wave(i32* mixed,const opxy::i16* table,u32& phase,i32 gain,i32 gain_step,i32 offset,i32 offset_step,opxy::Pitch pitch){
    u32 at=phase;
    for(unsigned i=0;i<64;++i){
        const i32 value=fine_sample(table,at);
        offset+=offset_step;
        at+=pitch[i]+static_cast<u32>(offset);
        if(Mode==full_gain)mixed[i]=value;
        else if(Mode==ramped)mixed[i]=opxy::q31::multiply(value,gain);
        else mixed[i]+=opxy::q31::multiply(value,gain);
        // Unsigned: a rising ramp may step past the top after its last sample.
        gain=static_cast<i32>(static_cast<u32>(gain)+static_cast<u32>(gain_step));
    }
    phase=at;
}
// Half of a linear crossfade of 128 samples; `from_gain` is the old wave's
// level. Two passes over one path of phases: together they would not fit the
// device's registers.
inline void fade_waves(i32* mixed,const opxy::i16* from,const opxy::i16* to,u32& phase,i32 from_gain,u32 fade,i32 offset,i32 offset_step,opxy::Pitch pitch){
    u32 again=phase;
    const i32 rise=static_cast<i32>(fade*16777216u-1);
    play_wave<ramped>(mixed,from,again,opxy::q31::multiply(from_gain,2147483647-rise),-(from_gain>>7),offset,offset_step,pitch);
    play_wave<ramped_over>(mixed,to,phase,rise,16777216,offset,offset_step,pitch);
}
// Pitches the tables do not reach: a quieter sine above them, silence where
// stock asks for none. Rare, so it checks every sample.
__attribute__((noinline)) void play_extremes(i32* mixed,const opxy::i16* from,const opxy::i16* to,u32& phase,i32 from_gain,i32 fade_from,
                                             i32 offset,i32 offset_step,opxy::Pitch pitch){
    for(unsigned i=0;i<64;++i){
        i32 value=opxy::q31::multiply(fine_sample(from,phase),from_gain);
        if(to){
            const i32 rise=static_cast<i32>(static_cast<u32>(fade_from+static_cast<i32>(i))*16777216u-1);
            value=opxy::q31::multiply(value,2147483647-rise)+opxy::q31::multiply(fine_sample(to,phase),rise);
        }
        offset+=offset_step;
        phase+=pitch[i]+static_cast<u32>(offset);
        mixed[i]=pitch[i]>bank_pitch[28]?fine_sample(sine,phase)/16*15:value;
    }
}
inline WaveTag wave_tag(const WaveKey& key){
    const WaveTag tag={0x80000000u|key.type|(key.pitch<<16)|(key.vowel<<24),key.pitch_mix|(key.vowel_mix<<16)};
    return tag;
}
// The entry holding a finished wave, plus one, or 0.
inline u32 find_wave(const PreparedCache& cache,const WaveKey& key){
    const WaveTag tag=wave_tag(key);
    for(unsigned entry=0;entry<wave_entries;++entry)
        if(cache.tags[entry].shape==tag.shape&&cache.tags[entry].mix==tag.mix)return entry+1;
    return 0;
}
// Points one of a render state's two names at an entry (plus one), or at none.
inline void hold_wave(PreparedCache& cache,opxy::u8& name,u32 entry){
    if(name)--cache.holders[name-1];
    if(entry)++cache.holders[entry-1];
    name=static_cast<opxy::u8>(entry);
}
// An entry no render state names, oldest first, plus one. It holds no finished
// wave until publish_wave.
inline u32 claim_wave(PreparedCache& cache){
    u32 entry=cache.next;
    while(cache.holders[entry])entry=(entry+1)&(wave_entries-1);
    cache.next=(entry+1)&(wave_entries-1);
    cache.tags[entry].shape=0;
    return entry+1;
}
inline void publish_wave(PreparedCache& cache,u32 named,const WaveKey& key){
    // The oscillators read one sample past a wave's end; it repeats the first.
    cache.waves[named-1][256]=cache.waves[named-1][0];
    cache.tags[named-1]=wave_tag(key);
}
// A new note starts from its nearest lower lead anchor, exactly as the bank
// renderer did: at once when that wave was heard before, otherwise after a
// quiet fundamental carries the onset for the four callbacks its preparation
// is spread across. The exact pitch/vowel/Cast wave then follows as a morph,
// like every later control or pitch change: prepared within sixteen
// callbacks and published at the sixteenth. Work per callback is bounded by
// the budgets in spectral.h, which the heaviest wave fits.
inline void update_table(RenderVoice& state,const WaveKey& wanted,PreparedCache& cache,unsigned user){
    opxy::u8* const used=cache.used[user];
    bool first=false;
    if(!state.initialized){
        state.current=wanted;state.current.type&=255;state.current.pitch_mix=state.current.vowel_mix=0;
        state.initialized=1;
        hold_wave(cache,used[0],0);hold_wave(cache,used[1],0);
        if(const u32 ready=find_wave(cache,state.current)){hold_wave(cache,used[0],ready);state.active=0;}
        else{
            state.target=state.current;state.cursor=0;state.building=1;state.active=2;state.cached_build=0;
            hold_wave(cache,used[0],claim_wave(cache));
            build_begin(state);
            state.build_work=build_cold(state.target);first=true;
        }
    }
    if(!state.building&&!state.fade&&!same_key(state.current,wanted)){
        state.target=wanted;state.cursor=0;state.building=1;
        opxy::u8& name=used[state.active==0?1:0];
        const u32 ready=find_wave(cache,state.target);
        state.cached_build=ready?1:0;
        hold_wave(cache,name,ready);
        if(!ready){
            hold_wave(cache,name,claim_wave(cache));
            build_begin(state);
            state.build_work=build_morph(state.target);
        }
    }
    if(state.building){
        const bool cold=state.active==2;
        const u32 name=used[state.active==0?1:0];
        if(!state.cached_build&&!first&&build_step(state,state.target,cache.waves[name-1],state.build_work)){
            state.cached_build=1;
            publish_wave(cache,name,state.target);
        }
        if(state.cursor<256)state.cursor+=cold?cold_cursor:morph_cursor;
        if(state.cursor>256)state.cursor=256;
        if(state.cached_build&&state.cursor==256){state.building=0;state.fade=1;}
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
// Aspiration: white noise through two one-pole filters, along its gain ramp.
// The noise is the top of a linear congruential sequence, whose weak low bits
// lie far below what is heard.
inline void breath_pass(RenderVoice& state,i32* breath,i32 gain,i32 gain_step){
    u32 noise=state.noise;
    i32 low=state.air_low,floor=state.air_floor;
    for(unsigned i=0;i<64;++i){
        noise=noise*1664525u+1013904223u;
        low+=((static_cast<i32>(noise)>>2)-low)>>1;
        const i32 band=low-floor;
        floor+=band>>3;
        gain+=gain_step;
        breath[i]=opxy::q31::multiply(band-(band>>3),gain);
    }
    state.noise=noise;state.air_low=low;state.air_floor=floor;
}
// Effort's low-pass, the note's gain ramp and the aspiration. Gains here are a
// quarter of their value, so the declared peak is a quarter of the output's.
inline void output_pass(RenderVoice& state,opxy::Output output,const i32* mixed,const i32* breath,i32 brightness,i32 gain,i32 gain_step){
    i32 lowpass=state.lowpass;
    const i32 peak=12288*16384,floor=-12288*16384;
    for(unsigned i=0;i<64;++i){
        lowpass+=opxy::q31::multiply(mixed[i]-lowpass,brightness);
        gain+=gain_step;
        i32 value=opxy::q31::multiply(lowpass,gain)+breath[i];
        value=value<peak?value:peak;
        value=value>floor?value:floor;
        output[i]=value*4;
    }
    state.lowpass=lowpass;
}
inline void render_sound(RenderVoice& state,opxy::Output output,opxy::Parameters parameters,opxy::Pitch pitch,PreparedCache& cache,unsigned user=0){
    const bool fresh=!state.initialized;
    if(fresh||pitch[0]!=state.seen_pitch||parameters[0]!=state.seen[0]||parameters[1]!=state.seen[1]||parameters[2]!=state.seen[2]){
        state.wanted=key_for(parameters,pitch[0]);
        state.seen_pitch=pitch[0];
        for(unsigned i=0;i<3;++i)state.seen[i]=parameters[i];
    }
    const WaveKey& wanted=state.wanted;
    const CharacterExpression& character=character_expression[wanted.type&255];
    if(fresh){
        state.attack_step=character.attack_step;
        state.vibrato_wait=character.vibrato_delay;
        state.vibrato_fade_step=character.vibrato_fade_step;
        state.vibrato_depth=character.vibrato_depth;
    }
    update_table(state,wanted,cache,user);
    const bool fading=state.fade!=0;
    const u32 destination=state.active==0?1:0;
    // Before its first wave is ready a note sounds a tenth of a sine, which is
    // stored at its own amplitude.
    const bool quiet=state.active==2;
    const opxy::i16* const from=quiet?sine:cache.waves[cache.used[user][state.active]-1];
    const opxy::i16* const to=fading?cache.waves[cache.used[user][destination]-1]:nullptr;
    const i32 from_gain=quiet?805306368:2147483647;
    const i32 previous_effort=state.effort;
    state.effort+=part<3>(effort_value(parameters[3])-state.effort);
    // Keep the authored Effort response while preventing its fixed low-pass
    // corner from swallowing upper-register fundamentals. Unity is stable.
    const i32 brightness=bound(10000+state.effort*22000/32768,
                               static_cast<i32>(pitch[0]>>12)>32768?32768:static_cast<i32>(pitch[0]>>12),32768);
    if(fresh)state.air_gain=character_air[wanted.type&255];
    else state.air_gain+=part<3>(character_air[wanted.type&255]-state.air_gain);
    const i32 air=(32768-state.effort)/512*state.air_gain/256;
    // Preserve the approved solo level; no extra-layer compensation.
    const i32 level=46341;
    const i32 volume_goal=(26000+state.effort/4)*level/32768;
    const i32 volume_start=(26000+previous_effort/4)*level/32768;
    const i32 offset_goal=pitch_delta(pitch[0],update_expression(state,character));
    const i32 offset=fresh?offset_goal:state.pitch_offset[0];
    const i32 offset_step=part<6>(offset_goal-offset);
    const u32 next_attack=static_cast<u32>(bound(static_cast<i32>(state.attack_phase+state.attack_step),0,32768));
    // Volume times onset, and volume times aspiration, each ramped as one gain.
    // Both curves rest at 32768 once the onset is over.
    const bool settled=state.attack_phase==32768;
    // The voice's also makes up the 15/16 that prepared waves are short of.
    const i32 voice_start=(settled?32768:attack_curve(state.attack_phase))*(volume_start*17476>>14);
    const i32 voice_goal=(settled?32768:attack_curve(next_attack))*(volume_goal*17476>>14);
    const i32 breath_start=(air*(settled?32768:air_envelope(state.attack_phase))>>8)*volume_start>>6;
    const i32 breath_goal=(air*(settled?32768:air_envelope(next_attack))>>8)*volume_goal>>6;
    i32 mixed[64],breath[64];
    u32 phase=state.phase[0];
    const bool ordinary=ordinary_pitch(pitch);
    if(!ordinary)play_extremes(mixed,from,to,phase,from_gain,static_cast<i32>(state.fade),offset,offset_step,pitch);
    else if(fading)fade_waves(mixed,from,to,phase,from_gain,state.fade,offset,offset_step,pitch);
    else if(quiet||!state.gains[0])play_wave<ramped>(mixed,from,phase,state.gains[0]?from_gain:0,state.gains[0]?0:from_gain/64,offset,offset_step,pitch);
    else play_wave<full_gain>(mixed,from,phase,0,0,offset,offset_step,pitch);
    state.phase[0]=phase;
    breath_pass(state,breath,breath_start,(breath_goal-breath_start)/64);
    output_pass(state,output,mixed,breath,brightness==32768?2147483647:brightness*65536,voice_start,(voice_goal-voice_start)/64);
    if(!ordinary)for(unsigned i=0;i<64;++i)if(!pitch[i]||pitch[i]>=0x7c000000u)output[i]=0;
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
    if(state)render_sound(*state,output,parameters,pitch,shared.prepared,voice.lease-1);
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
            const i32 value=(voice.handoff_sample>>7)*remaining+(output[i]>>7)*(128-remaining);
            output[i]=(!pitch[i]||pitch[i]>=0x7c000000u)?0:value;
            if(voice.handoff_remaining)--voice.handoff_remaining;
        }
    }
    voice.last_sample=output[63];
}
}
