#include <opxy/ui/MachineScreen.hpp>
#include "display.h"
#include "core.h"
#include "sine.h"
#include "voice_types.h"
#include "effort.h"
namespace troupe {
namespace {
using opxy::i32;
using opxy::u32;
using namespace opxy::draw;
const i32 idle_age=2048;
const i32 eye_hold_delay=184; // About 180 ms of continuously observed held notes.
const i32 startup_duration=273; // About 267 ms travel; outer pair completes at 300 ms.
const i32 startup_delay[display_singers]={0,17,17,34,34};
const i32 startup_end=startup_duration+34;
// The device redraws every part that moved and all that it overlaps. Measured on
// the OP-XY, a turn under the spotlights ran at 16 frames a second, so lights
// and projection marks wait until the figures stand still, then fade in.
const i32 lights_duration=123; // About 120 ms.
const i32 positions[display_singers]={2,1,3,0,4};
// Feet sit at equal angular (and arc-length) intervals on one circular U.
// Circle: center (240, -47.1111), radius 251.1111; Q10 samples at
// 0, half and full endpoint angle. The front baseline is 204, the back 132.
// The carousel adds the half-way and one-further samples, so a figure in
// transit follows the same circle. Whole steps are entries 0, 2 and 4.
const i32 arc_x[7]={0,49613,97361,141450,180224,212225,236251};
const i32 arc_y[7]={208896,204064,189751,166495,135168,96949,53274};
// Every authored silhouette shares this ground offset from the face origin.
// Voice selection changes the outline, never the face's screen height.
const i32 feet_y=29;
// A spotlight's artwork is 96 units tall above its floor point. Every beam
// starts just under the 20-pixel header, so it scales with its figure's depth.
// Palette steps: the lead's beam and pool; companions reach two thirds of them.
const i32 spot_top=21, spot_height=96;
const i32 spot_beam=3, spot_pool=6;
const i32 stagger[display_singers]={0,18,11,29,23};
// Interpolate the periodic table instead of stepping through whole samples.
inline i32 smooth_sine(u32 phase){
    phase&=65535;
    const u32 index=phase>>8, fraction=phase&255;
    return sine[index]+(sine[index+1]-sine[index])*static_cast<i32>(fraction)/256;
}
// The ring, left to right. A voice's neighbours here are its Cast companions,
// so the resting picture is the lead between the four voices it blends with.
const u32 ring_type[voice_count]={5,4,3,7,6,2,1,9,8,0};
const u32 ring_place[voice_count]={9,6,5,2,1,0,4,3,8,7};
const i32 turn_step=1<<20;
const i32 turn_ring=static_cast<i32>(voice_count)*turn_step;
static_assert((-3>>1)==-2,"The carousel spring uses arithmetic right shifts");
// A critically damped spring turns the ring the short way round to the selected
// voice: nine tenths of one step in about 125 ms, at rest by about 270 ms.
// Scrubbing retargets it without a restart. One iteration per elapsed millisecond.
inline void update_turn(DisplayState& state,u32 requested,u32 track,i32 elapsed,bool snap) {
    const i32 target=static_cast<i32>(ring_place[requested])*turn_step;
    if(!state.turn_initialized||state.turn_track!=track||snap) {
        state.turn_initialized=1; state.turn_track=track;
        state.turn_position=target; state.turn_velocity=0;
        return;
    }
    for(i32 time=0;time<elapsed;++time) {
        i32 error=target-state.turn_position;
        if(error>=turn_ring/2) error-=turn_ring;
        else if(error<-turn_ring/2) error+=turn_ring;
        const i32 speed=state.turn_velocity<0?-state.turn_velocity:state.turn_velocity;
        // A quarter of a pixel from its place the ring stops, without a slow tail.
        if((error<0?-error:error)<turn_step/384&&speed<256) {
            state.turn_position=target; state.turn_velocity=0;
            break;
        }
        state.turn_velocity+=(error>>10)-(state.turn_velocity>>4);
        state.turn_position+=state.turn_velocity;
        if(state.turn_position<0) state.turn_position+=turn_ring;
        else if(state.turn_position>=turn_ring) state.turn_position-=turn_ring;
    }
}
}
inline void display_reset(DisplayState& state) {
    state.notes.reset();
    state.phase=state.previous_event=0;
    state.pulse_age=idle_age;
    state.eye_hold_age=0;
    state.turn_position=state.turn_velocity=0;
    state.turn_initialized=state.turn_track=0;
    state.startup_track=state.startup_initialized=0; state.startup_age=0;
    state.settled_age=0;
}
inline void display(DisplayState& state,const opxy::SynthScreenInput& input,Frame& frame) {
    using namespace opxy::draw;
    const i32 elapsed=clamp(input.elapsed(),0,102);
    if(!state.startup_initialized||state.startup_track!=input.track().firmwareIndex()) {
        state.startup_initialized=1; state.startup_track=input.track().firmwareIndex(); state.startup_age=0;
    } else state.startup_age=clamp(state.startup_age+elapsed,0,startup_end);
    if(input.reducedMotion()) state.startup_age=startup_end;
    const bool snapshot=!state.notes.initialized||state.notes.track!=input.track().firmwareIndex();
    const auto events=state.notes.update(input);
    const bool singing=input.track().firmwareIndex()<8&&input.heldNotes().valueOr(opxy::draw::notes_unavailable)<=128&&input.heldNotes().valueOr(opxy::draw::notes_unavailable)!=0;
    // Short arpeggiator gates never close the eyes. Chord changes do not
    // restart the delay while at least one note remains continuously held.
    if(snapshot||!singing||events.hold_started) state.eye_hold_age=0;
    else state.eye_hold_age=clamp(state.eye_hold_age+elapsed,0,eye_hold_delay);
    const bool eyes_closed=singing&&state.eye_hold_age>=eye_hold_delay;
    if(snapshot||!singing||input.reducedMotion()) state.pulse_age=idle_age;
    else {
        state.pulse_age=clamp(state.pulse_age+elapsed,0,idle_age);
        if(events.hold_started||input.noteSerial()!=state.previous_event) state.pulse_age=0;
    }
    state.previous_event=input.noteSerial();
    if(snapshot||events.hold_started||events.hold_ended) state.phase=0;
    if(singing&&!input.reducedMotion()) state.phase+=static_cast<u32>(elapsed);
    else state.phase=0;
    const i32 vowel=clamp(input.slots()[0],0,2147483647)/65536;
    update_turn(state,voice_type(input.slots()[1]),input.track().firmwareIndex(),elapsed,input.reducedMotion()!=0);
    const bool travelling=state.startup_age<startup_end||state.turn_velocity!=0||
                          state.turn_position!=static_cast<i32>(ring_place[voice_type(input.slots()[1])])*turn_step;
    state.settled_age=travelling?0:input.reducedMotion()?lights_duration:clamp(state.settled_age+elapsed,0,lights_duration);
    const i32 ensemble=input.slots()[2]>=2147418112?32768:clamp(input.slots()[2],0,2147483647)/65536;
    const i32 vocal_effort=effort_value(input.slots()[3]);
    const u32 mouth_shape=static_cast<u32>((vowel*(mouth_steps-1)+16384)/32768);
    place(frame,background_node,0,0,unit,0,opxy::draw::Paint::keep);
    // The nearest ring place and how far the ring stands from it, within half a step.
    const i32 nearest=(state.turn_position+turn_step/2)>>20;
    const i32 offset=state.turn_position-nearest*turn_step;
    for(u32 s=0;s<display_singers;++s){
        // This figure's character, and its distance from the centre in Q10 steps.
        const i32 slot=positions[s]-2;
        const i32 travel=clamp(state.startup_age-startup_delay[s],0,startup_duration);
        const i32 t=travel*unit/startup_duration;
        // Cubic deceleration lands exactly, without a bounce or a residual offset.
        const i32 remaining=unit-t;
        const i32 arrival=unit-remaining*remaining/unit*remaining/unit;
        // The spotlights belong to the stage: one stands at each of the five
        // places and stays there while the carousel turns and its figure sways.
        // The centre is always lit; the others come up with Cast, to two thirds.
        const u32 wing=static_cast<u32>(slot<0?-slot:slot);
        const i32 lit=(wing?ensemble*2/3:32768)*state.settled_age/lights_duration;
        const u32 beam_shade=static_cast<u32>((lit*spot_beam+16384)/32768);
        const u32 pool_shade=static_cast<u32>((lit*spot_pool+16384)/32768);
        const i32 spot_x=240*unit+(slot<0?-arc_x[2*wing]:arc_x[2*wing]), floor=arc_y[2*wing];
        const i32 spot_scale=(floor-spot_top*unit)/spot_height;
        if(beam_shade)place(frame,beam_node+s,spot_x,floor,spot_scale,beam_shade,opxy::draw::Paint::fill_and_stroke);
        else hide(frame,beam_node+s);
        if(pool_shade)place(frame,pool_node+s,spot_x,floor,spot_scale,pool_shade,opxy::draw::Paint::fill_and_stroke);
        else hide(frame,pool_node+s);
        const u32 type=ring_type[static_cast<u32>(nearest+slot+static_cast<i32>(voice_count))%voice_count];
        const i32 place_q10=slot*unit-(offset>>10);
        const i32 distance=place_q10<0?-place_q10:place_q10;
        // Figures past the outer places fade out as they leave the stage.
        const i32 visible=clamp(unit-(distance-2*unit)*2,0,unit);
        const u32 mouths=s*mouth_steps, bodies=body_node+s*voice_count;
        if(!visible) {
            for(u32 shape=0;shape<mouth_steps;++shape) hide(frame,mouths+shape);
            for(u32 look=0;look<voice_count;++look) hide(frame,bodies+look);
            hide(frame,open_eyes_node+s);
            hide(frame,closed_eyes_node+s); hide(frame,projection_node+s);
            hide(frame,head_fill_node+s);
            for(u32 look=0;look<voice_count;++look) hide(frame,body_fill_node+s*voice_count+look);
            continue;
        }
        // The centre sings at full strength; the others follow Cast.
        const i32 weight=distance<unit?32768-(32768-ensemble)*distance/unit:ensemble;
        const u32 sample=static_cast<u32>(distance)>>9;
        const i32 between=distance&511;
        const i32 reach=arc_x[sample]+(arc_x[sample+1]-arc_x[sample])*between/512;
        const i32 ground=arc_y[sample]+(arc_y[sample+1]-arc_y[sample])*between/512;
        const i32 x=240*unit+(place_q10<0?-reach:reach);
        const i32 scale=1408+(ground-132*unit)*512/(72*unit);
        const i32 age=state.pulse_age-stagger[s];
        const bool moving=singing&&!input.reducedMotion()&&weight>0;
        const i32 pulse=!moving||age<0||age>420?0:(420-age)*1024/420;
        // 1.5 Hz horizontal sway, with a 125 ms smoothstep entrance.
        // Every part shares this pose; Y, scale and rotation stay fixed.
        const u32 phase=(state.phase*96u+s*9472u)&65535;
        const i32 ramp=static_cast<i32>(state.phase<128?state.phase:128)*8;
        const i32 ease=ramp*ramp/1024*(3072-2*ramp)/1024;
        const i32 shake_x=moving?smooth_sine(phase)*1280/32768*weight/32768*ease/1024:0;
        // Rise from below the screen while fanning out to the circular ground arc.
        // All artwork shares one origin, keeping eyes, mouth and silhouettes aligned.
        const i32 gather=(x-240*unit)/4;
        const i32 startup_x=-gather*(unit-arrival)/unit;
        const i32 startup_y=(300*unit-ground)*(unit-arrival)/unit;
        const i32 px=x+shake_x+startup_x, py=ground-feet_y*scale+startup_y;
        const u32 fade=static_cast<u32>(visible);
        const u32 shade=(static_cast<u32>(3+weight*9/32768+pulse*weight/32768/512)*fade+unit/2)/unit;
        // A figure is solid: its outlines are filled black, so neither the light
        // nor a farther figure shows through it.
        const u32 fills=body_fill_node+s*voice_count;
        for(u32 look=0;look<voice_count;++look) {
            if(look==type&&shade) {
                place(frame,fills+look,px,py,scale,shade,opxy::draw::Paint::stroke);
                place(frame,bodies+look,px,py,scale,shade,opxy::draw::Paint::stroke);
            } else { hide(frame,fills+look); hide(frame,bodies+look); }
        }
        // Only a light shows through a neck, so its fill waits with the lights.
        if(shade&&!travelling)place(frame,head_fill_node+s,px,py,scale,0,opxy::draw::Paint::keep);
        else hide(frame,head_fill_node+s);
        const u32 mouth_shade=(static_cast<u32>(2+weight*13/32768)*fade+unit/2)/unit;
        for(u32 shape=0;shape<mouth_steps;++shape) {
            if(shape==mouth_shape)
                place(frame,mouths+shape,px,py-10*scale,scale,mouth_shade,opxy::draw::Paint::stroke);
            else hide(frame,mouths+shape);
        }
        const u32 eye_shade=(static_cast<u32>(2+weight*11/32768)*fade+unit/2)/unit;
        if(eyes_closed) {
            hide(frame,open_eyes_node+s);
            place(frame,closed_eyes_node+s,px,py,scale,eye_shade,opxy::draw::Paint::stroke);
        } else {
            place(frame,open_eyes_node+s,px,py,scale,eye_shade,opxy::draw::Paint::fill_and_stroke);
            hide(frame,closed_eyes_node+s);
        }
        if(vocal_effort<128||weight==0||travelling) hide(frame,projection_node+s);
        else {
            const i32 flicker=moving?(smooth_sine(phase+16384)+32768)/16384:0;
            const i32 glow=clamp((vocal_effort*weight/32768)*(5+flicker)/32768+pulse/256,0,10);
            place(frame,projection_node+s,px,py,scale,(static_cast<u32>(glow)*fade+unit/2)/unit,opxy::draw::Paint::stroke);
        }
    }
}
}
