#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <climits>
#include "../display.cpp"
#include "arc_reference.h"
#include "../cast_members.h"

static_assert(sizeof(troupe::DisplayState)==64,"Declared display state budget");
static_assert(troupe::Frame::path_count==0&&troupe::Frame::node_count==216&&troupe::beam_node==156,
              "Five spotlights follow the five-figure native drawing contract");

static void require(bool ok,const char* message) {
    if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);}
}
static int voice_word(unsigned place) {
    return static_cast<int>((2*place+1)*2147483647LL/20);
}
static bool hidden(const opxy::draw::Node& node) {
    return node.x==opxy::draw::hidden_x*1024&&node.y==opxy::draw::hidden_y*1024;
}
static opxy::draw::Input controls(unsigned place,int vowel,int cast,int effort) {
    opxy::draw::Input input={};
    input.slots[0]=vowel;input.slots[1]=voice_word(place);input.slots[2]=cast;input.slots[3]=effort;
    return input;
}
// The character each of the five figures shows, or voice_count when it is off stage.
struct Stage { unsigned type[5]; int x[5]; unsigned shade[5]; unsigned shown; };
static Stage stage(const troupe::Frame& frame) {
    Stage result={};
    for(unsigned s=0;s<5;++s) {
        result.type[s]=troupe::voice_count;
        for(unsigned look=0;look<troupe::voice_count;++look) {
            const opxy::draw::Node& node=frame.nodes[troupe::body_node+s*troupe::voice_count+look];
            if(hidden(node)) {
                require(hidden(frame.nodes[troupe::body_fill_node+s*troupe::voice_count+look]),
                        "No fill is left on stage without its silhouette");
                continue;
            }
            require(result.type[s]==troupe::voice_count,"Each figure wears exactly one silhouette");
            result.type[s]=look;result.x[s]=node.x;result.shade[s]=node.shade;++result.shown;
            const opxy::draw::Node& fill=frame.nodes[troupe::body_fill_node+s*troupe::voice_count+look];
            const opxy::draw::Node& head=frame.nodes[troupe::head_fill_node+s];
            require(fill.x==node.x&&fill.y==node.y&&fill.scale==node.scale&&
                    fill.shade==node.shade&&fill.paint==opxy::draw::Paint::stroke,
                    "A figure's outline and its open lines share one pose and shade");
            require(hidden(head)||(head.x==node.x&&head.y==node.y&&head.scale==node.scale&&head.paint==opxy::draw::Paint::keep),
                    "The neck's black fill lies exactly under its figure");
        }
        if(result.type[s]==troupe::voice_count)
            require(hidden(frame.nodes[troupe::head_fill_node+s]),"No head fill is left on stage without its figure");
    }
    return result;
}
static bool find(const Stage& now,unsigned type,int& x,unsigned& shade) {
    for(unsigned s=0;s<5;++s)if(now.type[s]==type){x=now.x[s];shade=now.shade[s];return true;}
    return false;
}
static troupe::Frame resting(unsigned place,int vowel,int cast,int effort) {
    troupe::DisplayState state={};troupe::Frame frame={};
    troupe::display_reset(state);
    opxy::draw::Input input=controls(place,vowel,cast,effort);
    troupe::display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
    input.elapsed=102;
    for(unsigned i=0;i<8;++i)troupe::display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
    return frame;
}
static bool same(const troupe::Frame& a,const troupe::Frame& b) {
    return std::memcmp(&a,&b,sizeof(a))==0;
}
// The figures themselves: every node the arc drew, before the spotlights.
static bool same_figures(const troupe::Frame& a,const troupe::Frame& b) {
    if(std::memcmp(a.nodes,b.nodes,troupe::head_fill_node*sizeof(a.nodes[0]))!=0)return false;
    // The reference drew each face as its own node; it is now part of the figure.
    for(unsigned s=0;s<5;++s) {
        const opxy::draw::Node& now=a.nodes[troupe::head_fill_node+s];
        const opxy::draw::Node& face=b.nodes[troupe::head_fill_node+s];
        if(now.x!=face.x||now.y!=face.y||now.scale!=face.scale)return false;
    }
    return true;
}
static bool dark(const troupe::Frame& frame) {
    for(unsigned s=0;s<5;++s)
        if(!hidden(frame.nodes[troupe::beam_node+s])||!hidden(frame.nodes[troupe::pool_node+s])||
           !hidden(frame.nodes[troupe::projection_node+s])||!hidden(frame.nodes[troupe::head_fill_node+s]))return false;
    return true;
}
// Parts on screen that differ from the last frame: what the device redraws.
static unsigned redrawn(const troupe::Frame& now,const troupe::Frame& before) {
    unsigned count=0;
    for(unsigned node=0;node<troupe::Frame::node_count;++node)
        count+=!hidden(now.nodes[node])&&std::memcmp(&now.nodes[node],&before.nodes[node],sizeof(now.nodes[0]))!=0;
    return count;
}
static unsigned light(const troupe::Frame& frame,unsigned node) {
    return hidden(frame.nodes[node])?0:frame.nodes[node].shade;
}

// With the ring at rest the carousel is the approved arc, frame for frame.
static unsigned rest_checks() {
    const int casts[3]={0,INT_MAX/3,INT_MAX},efforts[2]={0,INT_MAX},vowels[3]={0,INT_MAX/2,INT_MAX};
    unsigned frames=0;
    for(unsigned place=0;place<10;++place)for(int cast:casts)for(int effort:efforts)for(int vowel:vowels)
    for(unsigned reduced=0;reduced<2;++reduced) {
        troupe::DisplayState state={};troupe_arc::DisplayState before={};
        troupe::Frame frame={},reference={};
        troupe::display_reset(state);troupe_arc::display_reset(before);
        opxy::draw::Input input=controls(place,vowel,cast,effort);
        input.reduced_motion=reduced;
        for(unsigned step=0;step<120;++step) {
            input.elapsed=step==0?0:step>=56&&step<60?102:16;
            if(step==30){input.held_notes=2;++input.note_serial;}
            if(step==46)++input.note_serial;
            if(step==70){input.held_notes=0;++input.note_off_serial;}
            if(step==80)input.track=3;
            troupe::display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
            troupe_arc::display(before,input,reference);
            require(opxy::draw::valid(frame),"Every resting frame satisfies the drawing contract");
            if(state.startup_age<troupe::startup_end){require(dark(frame),"The entrance waits in the dark");continue;}
            require(same_figures(frame,reference),"A resting carousel draws the approved five figures exactly");
            ++frames;
        }
    }
    return frames;
}

// One turn of the ring from one voice to another, in 8 ms frames.
static unsigned turn(unsigned from,unsigned to,int cast,bool singing,unsigned limit) {
    troupe::DisplayState state={};troupe::Frame frame={};
    troupe::display_reset(state);
    opxy::draw::Input input=controls(from,INT_MAX/2,cast,INT_MAX/2);
    troupe::display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
    input.elapsed=102;
    for(unsigned i=0;i<8;++i)troupe::display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
    require(same(frame,resting(from,INT_MAX/2,cast,INT_MAX/2)),"The ring starts at rest");
    if(singing){input.held_notes=1;++input.note_serial;}
    const unsigned lead=troupe::voice_order[to];
    const troupe::Frame target=resting(to,INT_MAX/2,cast,INT_MAX/2);
    const unsigned forward=(to+10-from)%10;
    input.slots[1]=voice_word(to);input.elapsed=8;
    int previous_x=0;unsigned previous_shade=0;bool seen=false;
    unsigned frames=0,arrived=0;
    for(;frames<200;++frames) {
        const troupe::Frame last=frame;
        troupe::display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        const bool stopped=state.turn_velocity==0&&state.turn_position==static_cast<int>(troupe::ring_place[lead])<<20;
        require(stopped||redrawn(frame,last)<=20,"A step of the carousel redraws at most twenty parts");
        require(opxy::draw::valid(frame),"Every frame of a turn satisfies the drawing contract");
        const Stage now=stage(frame);
        require(now.shown>=4&&now.shown<=5,"Five figures stay on stage, one changing over at the wings");
        if(!stopped)require(dark(frame),"Lights and marks wait while the carousel turns");
        int x=0;unsigned shade=0;
        if(find(now,lead,x,shade)) {
            if(seen) {
                const int moved=x-previous_x;
                require((moved<0?-moved:moved)<=64*1024,"The ring moves without jumps");
                // Higher voices arrive from the left, lower ones from the right.
                if(forward==1)require(moved>=0||singing,"The next voice travels right into the centre");
                if(forward==9)require(moved<=0||singing,"The previous voice travels left into the centre");
                if(forward==1||forward==9)
                    require(singing||shade>=previous_shade,"The arriving lead brightens on its way in");
            }
            previous_x=x;previous_shade=shade;seen=true;
        } else require(!seen,"The arriving lead never leaves the stage again");
        if(stopped){arrived=frames+1;break;}
    }
    require(arrived!=0&&arrived*8<=limit,"The ring comes to rest in time");
    unsigned pool=light(frame,troupe::pool_node);
    for(unsigned step=0;step<16;++step) {
        troupe::display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        require(light(frame,troupe::pool_node)>=pool,"The lights come back steadily");
        pool=light(frame,troupe::pool_node);
    }
    if(!singing)require(same(frame,target),"A finished turn is the selected voice's resting picture");
    const Stage now=stage(frame);
    for(unsigned s=0;s<5;++s)
        require(now.type[s]==troupe::cast_members[lead][s],"The lead rests between its four Cast companions");
    require(light(frame,troupe::beam_node)==3&&light(frame,troupe::pool_node)==6,"A finished turn leaves the lead fully lit");
    return arrived*8;
}

// The lead is always under its spotlight; the others' lights follow Cast.
static void spotlight_checks() {
    using namespace troupe;
    for(unsigned place=0;place<10;++place) {
        unsigned previous[2]={0,0};
        for(unsigned step=0;step<=64;++step) {
            const int cast=step==64?INT_MAX:static_cast<int>(step*(2147483647LL/64));
            const troupe::Frame frame=resting(place,INT_MAX/2,cast,INT_MAX/2);
            require(opxy::draw::valid(frame),"Lit frames satisfy the drawing contract");
            const opxy::draw::Node& beam=frame.nodes[beam_node];
            const opxy::draw::Node& pool=frame.nodes[pool_node];
            require(light(frame,beam_node)==3&&light(frame,pool_node)==6,"The selected voice is lit at every Cast setting");
            require(beam.x==240*1024&&beam.y==208896&&pool.x==beam.x&&pool.y==beam.y&&pool.scale==beam.scale,
                    "The lead's light lands on the floor under its feet");
            require(beam.y-96*beam.scale==21*1024,"Every beam starts just under the header");
            for(unsigned s=1;s<5;++s) {
                const unsigned b=light(frame,beam_node+s),p=light(frame,pool_node+s);
                require(b==light(frame,beam_node+1)&&p==light(frame,pool_node+1),"The four companions are lit alike");
                if(b)require(frame.nodes[beam_node+s].x==frame.nodes[head_fill_node+s].x&&
                             frame.nodes[beam_node+s].y-96*frame.nodes[beam_node+s].scale<=21*1024+96&&
                             frame.nodes[beam_node+s].y-96*frame.nodes[beam_node+s].scale>=21*1024-96,
                             "Each companion's beam stands over it and reaches the top of the stage");
            }
            const unsigned b=light(frame,beam_node+1),p=light(frame,pool_node+1);
            require(b>=previous[0]&&p>=previous[1],"Companion lights only grow with Cast");
            require(b<3&&p<6,"No companion is lit as brightly as the lead");
            if(step==0)require(b==0&&p==0,"Without Cast only the lead is lit");
            if(step==64)require(b==2&&p==4,"Full Cast lights the companions to two thirds");
            previous[0]=b;previous[1]=p;
        }
    }
    // A singer sways inside a light that stands still.
    DisplayState state={};troupe::Frame frame={};display_reset(state);
    opxy::draw::Input input=controls(4,INT_MAX/2,INT_MAX,INT_MAX);
    display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
    require(light(frame,beam_node)==0&&light(frame,pool_node)==0,"The lights come up with the entrance");
    input.elapsed=16;
    unsigned previous=0;
    for(unsigned step=0;step<30;++step) {
        display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        require(light(frame,pool_node)>=previous,"The lights come up steadily");
        previous=light(frame,pool_node);
    }
    require(previous==6,"The entrance ends with the lead lit");
    input.held_notes=1;++input.note_serial;
    bool swayed=false;
    for(unsigned step=0;step<40;++step) {
        display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        if(frame.nodes[head_fill_node].x!=240*1024)swayed=true;
        require(frame.nodes[beam_node].x==240*1024&&frame.nodes[pool_node].x==240*1024,"A spotlight does not sway with its singer");
    }
    require(swayed,"The singer still sways");
}

int main() {
    using namespace troupe;
    for(unsigned lead=0;lead<voice_count;++lead)for(unsigned s=0;s<5;++s)
        require(ring_type[(ring_place[lead]+10+positions[s]-2)%10]==cast_members[lead][s]&&ring_type[ring_place[lead]]==lead,
                "Ring neighbours are each voice's Cast companions");
    const unsigned rest_frames=rest_checks();
    spotlight_checks();

    unsigned longest_step=0,longest_jump=0;
    for(unsigned from=0;from<10;++from)for(unsigned to=0;to<10;++to)if(from!=to)
    for(unsigned mode=0;mode<3;++mode) {
        const unsigned apart=(to+10-from)%10,steps=apart>5?10-apart:apart;
        const unsigned time=turn(from,to,mode==1?INT_MAX:INT_MAX/4,mode==2,steps==1?272:368);
        if(steps==1&&time>longest_step)longest_step=time;
        if(time>longest_jump)longest_jump=time;
    }

    // The same elapsed time gives the same ring position at any frame rate.
    int positions_after[3];
    const int slices[3]={1,16,96};
    for(unsigned rate=0;rate<3;++rate) {
        DisplayState state={};troupe::Frame frame={};display_reset(state);
        opxy::draw::Input input=controls(2,0,0,0);
        display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        input.slots[1]=voice_word(6);input.elapsed=slices[rate];
        for(int time=0;time<96;time+=slices[rate])display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        positions_after[rate]=state.turn_position;
    }
    require(positions_after[0]==positions_after[1]&&positions_after[1]==positions_after[2],
            "The turn does not depend on the frame rate");

    // Scrubbing: a new voice on every frame, then rest on the last one.
    unsigned random=12345,fingerprint=2166136261u,scrubbed=0;
    for(unsigned run=0;run<64;++run) {
        DisplayState state={};troupe::Frame frame={};display_reset(state);
        opxy::draw::Input input=controls(run%10,INT_MAX/2,INT_MAX/2,INT_MAX);
        display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        input.elapsed=102;
        for(unsigned i=0;i<8;++i)display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        unsigned place=run%10;
        for(unsigned step=0;step<240;++step) {
            random=random*1664525u+1013904223u;
            if(run&1)place=(place+(step&16?1:9))%10;
            else if((random>>24)<96)place=(random>>12)%10;
            input.slots[1]=voice_word(place);
            input.elapsed=static_cast<int>(4+(random>>28));
            if(step==60){input.held_notes=3;++input.note_serial;}
            if(step==180){input.held_notes=0;++input.note_off_serial;}
            display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
            require(opxy::draw::valid(frame),"Scrubbed frames satisfy the drawing contract");
            const Stage now=stage(frame);
            require(now.shown>=4&&now.shown<=5,"Scrubbing keeps five figures on stage");
            if(state.settled_age==0)require(dark(frame),"Scrubbing Voice keeps the lights and marks waiting");
            for(unsigned node=0;node<troupe::Frame::node_count;++node)
                fingerprint=(((fingerprint^static_cast<unsigned>(frame.nodes[node].x))*16777619u)
                             ^(static_cast<unsigned>(frame.nodes[node].y)+frame.nodes[node].shade))*16777619u;
            ++scrubbed;
        }
        input.elapsed=16;
        for(unsigned step=0;step<60;++step)display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        require(same(frame,resting(place,INT_MAX/2,INT_MAX/2,INT_MAX)),"Scrubbing ends on the selected voice at rest");
    }
    if(fingerprint!=0xc606d62fu){std::fprintf(stderr,"FAIL: carousel motion fingerprint is %08x\n",fingerprint);return 1;}

    // Reduced motion and a track change place the ring at once.
    for(unsigned mode=0;mode<2;++mode) {
        DisplayState state={};troupe::Frame frame={};display_reset(state);
        opxy::draw::Input input=controls(1,INT_MAX/2,INT_MAX/2,0);
        display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        input.elapsed=102;
        for(unsigned i=0;i<8;++i)display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        input.slots[1]=voice_word(7);input.elapsed=8;
        if(mode==0)input.reduced_motion=1;else input.track=5;
        display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
        require(state.turn_velocity==0&&state.turn_position==static_cast<int>(ring_place[voice_order[7]])<<20,
                "Reduced motion and a new track show the selected voice without travel");
        const Stage now=stage(frame);
        require(now.type[0]==voice_order[7]&&now.shown==5,"The selected voice stands in the centre");
    }
    // The entrance redraws no more than a turn does.
    {
        DisplayState state={};troupe::Frame frame={};display_reset(state);
        opxy::draw::Input input=controls(5,INT_MAX/2,INT_MAX,INT_MAX);
        display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);input.elapsed=16;
        while(state.startup_age<startup_end) {
            const troupe::Frame last=frame;
            display(state,opxy::SynthScreenInput{input, false, {}, {}, {}},frame);
            if(state.startup_age<startup_end)require(redrawn(frame,last)<=20,"A step of the entrance redraws at most twenty parts");
        }
    }
    std::printf("PASS: %u resting frames equal the approved arc under its spotlights; 270 turns end on the lead between its Cast, one step within %u ms and any jump within %u ms; %u scrubbed frames valid; motion fingerprint %08x.\n",
                rest_frames,longest_step,longest_jump,scrubbed,fingerprint);
}
