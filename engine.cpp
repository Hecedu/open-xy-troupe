#include "core.h"
#include "spectral.h"
#include "effort.h"
#include "expression.h"
#include "choir.h"
#include "breath.h"
#include <opxy/math/Q31.hpp>
#include <opxy/math/Q15.hpp>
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
    state.initialized=state.building=state.cursor=state.fade=state.cached_build=0;
    state.active=2;state.lowpass=state.effort=0;
    state.attack_phase=state.attack_step=state.vibrato_wait=state.vibrato_envelope=state.vibrato_fade_step=0;
    state.vibrato_depth=0;state.air_gain=0;state.voice_gain=state.breath_gain=0;
    state.vibrato_phase[0]=random_word(state.random);
    state.noise=state.random;
    state.drift_wait[0]=128+(random_word(state.random)&255);
    state.drift[0]=state.drift_target[0]=state.pitch_offset[0]=0;
}
inline i32 sample(const opxy::i16* table,u32 phase){
    const u32 index=phase>>24;
    // Every table repeats its first sample after its last.
    const i32 a=table[index],b=table[index+1];
    return a+((b-a)*static_cast<i32>((phase>>16)&255)>>8);
}
// Prepared waves are stored at 15/4 of their amplitude (spectral.h). Audio
// inside a block is held as i16 units times 2^15 * 15/16, so gains are single
// Q31 products and nothing needs rounding until the output word.
inline i32 fine_sample(const opxy::i16* table,u32 phase){
    const opxy::i16* const at=table+(phase>>24);
    const i32 a=at[0],b=at[1];
    return a*8192+opxy::q15::product(b-a,static_cast<i32>((phase<<8)>>19));
}
// True when the block's pitch is above silence and within the tables, as in all
// but extreme blocks: the loops then need no check of their own. Stock moves a
// pitch one way within a block, so its ends and middle speak for the rest; any
// pitch at all still reads inside a table.
inline bool ordinary_pitch(opxy::Pitch pitch){
    // Either difference turns negative for a pitch outside 1..limit.
    const u32 limit=bank_pitch[28];
    return static_cast<i32>((limit-pitch[0])|(pitch[0]-1u)|(limit-pitch[31])|(pitch[31]-1u)|(limit-pitch[63])|(pitch[63]-1u))>=0;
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
__attribute__((noinline)) void fade_waves(i32* mixed,const opxy::i16* from,const opxy::i16* to,u32& phase,i32 from_gain,u32 fade,i32 offset,i32 offset_step,opxy::Pitch pitch){
    u32 again=phase;
    const i32 rise=static_cast<i32>(fade*16777216u-1);
    play_wave<ramped>(mixed,from,again,opxy::q31::multiply(from_gain,2147483647-rise),-(from_gain>>7),offset,offset_step,pitch);
    play_wave<ramped_over>(mixed,to,phase,rise,16777216,offset,offset_step,pitch);
}
// A note's first block, rising from nothing, and its wait for a first wave.
__attribute__((noinline)) void play_quiet(i32* mixed,const opxy::i16* table,u32& phase,i32 gain,i32 gain_step,i32 offset,i32 offset_step,opxy::Pitch pitch){
    play_wave<ramped>(mixed,table,phase,gain,gain_step,offset,offset_step,pitch);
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
inline u32 wave_mark(const WaveTag& tag){
    const u32 mixed=(tag.shape^(tag.shape>>8)^(tag.shape>>16)^(tag.shape>>21)^(tag.mix>>5)^(tag.mix>>13)^(tag.mix>>22))&255;
    return mixed?mixed:1;
}
// The entry holding a finished wave, plus one, or 0.
inline u32 find_wave(const PreparedCache& cache,const WaveKey& key){
    const WaveTag tag=wave_tag(key);
    const u32 mark=wave_mark(tag);
    for(unsigned entry=0;entry<wave_entries;++entry)
        if(cache.marks[entry]==mark&&cache.tags[entry].shape==tag.shape&&cache.tags[entry].mix==tag.mix)return entry+1;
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
    cache.tags[entry].shape=0;cache.marks[entry]=0;
    return entry+1;
}
inline void publish_wave(PreparedCache& cache,u32 named,const WaveKey& key){
    // The oscillators read one sample past a wave's end; it repeats the first.
    cache.waves[named-1][256]=cache.waves[named-1][0];
    const WaveTag tag=wave_tag(key);
    cache.tags[named-1]=tag;cache.marks[named-1]=static_cast<opxy::u8>(wave_mark(tag));
}
// A new note starts from its nearest lower lead anchor, exactly as the bank
// renderer did: at once when that wave was heard before, otherwise after a
// quiet fundamental carries the onset for the callbacks its preparation is
// spread across. The exact pitch/vowel/Cast wave then follows as a morph, like
// every later control or pitch change. The worst block decides how many voices
// fit, so no callback does two of these: start a note, look a wave up, prepare
// a part of one, fade to it. The parts are bounded by the budgets in spectral.h.
__attribute__((noinline)) void change_table(RenderVoice& state,PreparedCache& cache,unsigned user){
    opxy::u8* const used=cache.used[user];
    if(!state.initialized){
        state.current=state.wanted;state.current.type&=255;state.current.pitch_mix=state.current.vowel_mix=0;
        state.initialized=1;state.stale=1;
        hold_wave(cache,used[0],0);hold_wave(cache,used[1],0);
        if(const u32 ready=find_wave(cache,state.current)){hold_wave(cache,used[0],ready);state.active=0;}
        else{
            state.target=state.current;state.cursor=0;state.building=1;state.active=2;state.cached_build=0;
            hold_wave(cache,used[0],claim_wave(cache));
            build_begin(state);
        }
        return;
    }
    if(!state.building){
        state.stale=0;
        if(same_key(state.current,state.wanted))return;
        state.target=state.wanted;state.cursor=1;state.building=1;
        opxy::u8& name=used[state.active==0?1:0];
        const u32 ready=find_wave(cache,state.target);
        state.cached_build=ready?1:0;
        hold_wave(cache,name,ready);
        if(!ready){
            hold_wave(cache,name,claim_wave(cache));
            build_begin(state);
        }
        return;
    }
    const bool cold=state.active==2;
    ++state.cursor;
    if(state.cached_build){
        if(cold||state.cursor>=morph_callbacks){state.building=0;state.fade=1;state.stale=1;}
        return;
    }
    const u32 name=used[state.active==0?1:0];
    if(build_step(state,state.target,cache.waves[name-1],cold?cold_budget:morph_budget)){
        state.cached_build=1;
        publish_wave(cache,name,state.target);
    }
}
inline i32 attack_curve(u32 t){return static_cast<i32>(((t*t>>15)*(98304-2*t))>>15);}
inline i32 air_envelope(u32 phase){
    const u32 lead=static_cast<u32>(attack_curve(phase<8192?phase*4:32768));
    return static_cast<i32>(lead*(49152-static_cast<u32>(attack_curve(phase))/2)>>15);
}
// Products stay within signed 32 bits even for the full unsigned pitch input.
inline i32 pitch_delta(u32 pitch,i32 tuning){
    return static_cast<i32>(pitch>>16)*tuning+(static_cast<i32>(pitch&65535)*tuning>>16);
}
// Vibrato and drift, as a Q16 pitch ratio. Shifts here round down, a small
// fraction of a cent.
inline i32 update_expression(RenderVoice& state){
    if(state.vibrato_wait)--state.vibrato_wait;
    else{
        const u32 envelope=state.vibrato_envelope+state.vibrato_fade_step;
        state.vibrato_envelope=envelope<32768?envelope:32768;
    }
    state.vibrato_depth+=(state.vibrato_goal-state.vibrato_depth)>>3;
    const i32 depth=static_cast<i32>(static_cast<u32>(state.vibrato_depth)*state.vibrato_envelope>>15);
    if(state.drift_wait[0])--state.drift_wait[0];
    else{
        const u32 word=random_word(state.random);
        state.drift_target[0]=(static_cast<i32>(word&127)-64)*256;
        state.drift_wait[0]=256+(word>>24);
    }
    state.drift[0]+=(state.drift_target[0]-state.drift[0])>>7;
    const i32 vibrato=sample(sine,state.vibrato_phase[0])*depth>>15;
    state.vibrato_phase[0]+=state.vibrato_rate;
    return vibrato+(state.drift[0]>>8);
}
// Effort's low-pass, the note's gain ramp and the aspiration over it. The
// loudest wave at the highest gain stays 1.5% inside the declared peak
// (tests/spectral.cpp), so nothing here needs a limit. The aspiration is
// filtered noise (breath.h), from a new place every
// block: it stays in step with itself for fewer samples than a block has.
inline void output_pass(RenderVoice& state,opxy::Output output,const i32* mixed,i32 brightness,i32 gain,i32 gain_step,i32 air,i32 air_step){
    state.noise=state.noise*1664525u+1013904223u;
    const opxy::i8* noise=breath_noise+(state.noise>>21);
    static_assert(breath_frames==2048,"The top eleven bits choose where");
    i32 lowpass=state.lowpass;
    for(unsigned i=0;i<64;++i){
        lowpass+=opxy::q31::multiply(mixed[i]-lowpass,brightness);
        gain+=gain_step;air+=air_step;
        output[i]=(opxy::q31::multiply(lowpass,gain)+opxy::q31::multiply(*noise++*16777216,air))*4;
    }
    state.lowpass=lowpass;
}
// A note's first block, and any block whose controls or pitch are new.
__attribute__((noinline)) void change_controls(RenderVoice& state,opxy::Parameters parameters,u32 pitch){
    state.wanted=key_for(parameters,pitch);
    state.stale=1;
    state.seen_pitch=pitch;
    for(unsigned i=0;i<3;++i)state.seen[i]=parameters[i];
    const u32 type=state.wanted.type&255;
    const CharacterExpression& character=character_expression[type];
    state.vibrato_rate=character.vibrato_rate;state.vibrato_goal=character.vibrato_depth;state.air_goal=character_air[type];
    if(!state.initialized){
        state.attack_step=character.attack_step;
        state.vibrato_wait=character.vibrato_delay;
        state.vibrato_fade_step=character.vibrato_fade_step;
        state.vibrato_depth=state.vibrato_goal;state.air_gain=state.air_goal;
    }
}
#define troupe_rare(condition) __builtin_expect(!!(condition),0)
inline void render_sound(RenderVoice& state,opxy::Output output,opxy::Parameters parameters,opxy::Pitch pitch,PreparedCache& cache,unsigned user=0){
    if(troupe_rare(pitch[0]!=state.seen_pitch||parameters[0]!=state.seen[0]||parameters[1]!=state.seen[1]||parameters[2]!=state.seen[2]||!state.initialized))
        change_controls(state,parameters,pitch[0]);
    if(troupe_rare(state.building|(state.stale&(state.fade==0))))change_table(state,cache,user);
    const bool fading=state.fade!=0;
    const u32 destination=state.active==0?1:0;
    // Before its first wave is ready a note sounds a tenth of a sine, which is
    // stored at its own amplitude.
    const bool quiet=state.active==2;
    const opxy::i16* const from=quiet?sine:cache.waves[cache.used[user][state.active]-1];
    const opxy::i16* const to=fading?cache.waves[cache.used[user][destination]-1]:nullptr;
    const i32 from_gain=quiet?805306368:2147483647;
    state.effort+=(effort_value(parameters[3])-state.effort)>>3;
    // Keep the authored Effort response while preventing its fixed low-pass
    // corner from swallowing upper-register fundamentals. Unity is stable.
    const i32 corner=static_cast<i32>(10000+(static_cast<u32>(state.effort)*22000>>15)),fundamental=static_cast<i32>(pitch[0]>>12);
    i32 brightness=corner>fundamental?corner:fundamental;
    if(brightness>32768)brightness=32768;
    state.air_gain+=(state.air_goal-state.air_gain)>>3;
    const i32 air=static_cast<i32>((static_cast<u32>(32768-state.effort)>>9)*static_cast<u32>(state.air_gain)>>8);
    // Preserve the approved solo level; no extra-layer compensation.
    const i32 volume=static_cast<i32>(static_cast<u32>(26000+(state.effort>>2))*46341>>15);
    const i32 offset_goal=pitch_delta(pitch[0],update_expression(state));
    const i32 offset=state.pitch_offset[0],offset_step=(offset_goal-offset)>>6;
    // Volume times onset, and volume times aspiration, each ramped as one gain
    // from where the last block left it. Both curves rest at 32768 once the
    // onset is over.
    i32 onset=32768,breath_onset=32768;
    if(troupe_rare(state.attack_phase<32768)){
        const u32 attack=state.attack_phase+state.attack_step;
        state.attack_phase=attack<32768?attack:32768;
        onset=attack_curve(state.attack_phase);breath_onset=air_envelope(state.attack_phase);
    }
    // The voice's also makes up the 15/16 that prepared waves are short of.
    const i32 voice_start=state.voice_gain,breath_start=state.breath_gain;
    const i32 voice_goal=onset*(volume*17476>>14);
    // A quarter, as the noise is held four times up.
    const i32 breath_goal=(air*breath_onset>>8)*volume>>8;
    state.voice_gain=voice_goal;state.breath_gain=breath_goal;
    i32 mixed[64];
    u32 phase=state.phase[0];
    const bool ordinary=ordinary_pitch(pitch);
    if(troupe_rare(!ordinary))play_extremes(mixed,from,to,phase,from_gain,static_cast<i32>(state.fade),offset,offset_step,pitch);
    else if(troupe_rare(fading))fade_waves(mixed,from,to,phase,from_gain,state.fade,offset,offset_step,pitch);
    else if(troupe_rare(quiet|!state.gains[0]))play_quiet(mixed,from,phase,state.gains[0]?from_gain:0,state.gains[0]?0:from_gain/64,offset,offset_step,pitch);
    else play_wave<full_gain>(mixed,from,phase,0,0,offset,offset_step,pitch);
    state.phase[0]=phase;
    output_pass(state,output,mixed,brightness==32768?2147483647:brightness*65536,voice_start,(voice_goal-voice_start)>>6,breath_start,(breath_goal-breath_start)>>6);
    if(troupe_rare(!ordinary))for(unsigned i=0;i<64;++i)if(!pitch[i]||pitch[i]>=0x7c000000u)output[i]=0;
    state.pitch_offset[0]=offset_goal;state.gains[0]=32768;
    if(troupe_rare(fading)){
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
// A handle whose render state went to another note, or is still fading out
// from that: its last sample falls to nothing over 128 frames.
__attribute__((noinline)) void render_handoff(Voice& voice,opxy::Output output,opxy::Pitch pitch,bool lost){
    if(lost){
        if(voice.lease){
            voice.handoff_sample=voice.last_sample;
            voice.handoff_remaining=voice.last_sample?128:0;
            voice.lease=0;
        }
        for(unsigned i=0;i<64;++i)output[i]=0;
    }
    for(unsigned i=0;i<64&&voice.handoff_remaining;++i){
        const i32 remaining=static_cast<i32>(voice.handoff_remaining);
        const i32 value=(voice.handoff_sample>>7)*remaining+(output[i]>>7)*(128-remaining);
        output[i]=(!pitch[i]||pitch[i]>=0x7c000000u)?0:value;
        --voice.handoff_remaining;
    }
}
inline void render(Voice& voice,Shared& shared,u32 owner,opxy::Output output,opxy::Parameters parameters,opxy::Pitch pitch){
    RenderVoice* state=shared.voices.get(owner,voice.lease);
    if(!troupe_rare(!state))render_sound(*state,output,parameters,pitch,shared.prepared,voice.lease-1);
    if(troupe_rare(!state||voice.handoff_remaining))render_handoff(voice,output,pitch,!state);
    voice.last_sample=output[63];
}
#undef troupe_rare
}
