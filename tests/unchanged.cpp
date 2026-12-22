// Everything the voices and the choir output, against a frozen fingerprint.
// Change it only with the sound. This one is the even-work engine's: against the
// one before it, every wave is bit for bit the same and held notes match within
// 0.4 dB in every band. The breath comes from a table, drift draws other random
// steps, and a wave never heard before arrives up to four callbacks later.
#include "engine.cpp"
#include <cstdio>
#include <cstring>
using namespace troupe;
static Shared shared;static Voice voices[4];static TrackState tracks[8];
static unsigned state=1;
static unsigned next(){state=state*1664525u+1013904223u;return state>>8;}
static opxy::u32 note(){const unsigned at=next()%28,mix=next()&255;return bank_pitch[at]+(bank_pitch[at+1]-bank_pitch[at])/256*mix;}
int main(){
    unsigned long long hash=1469598103934665603ull;
    const auto take=[&](opxy::i32 value){hash=(hash^static_cast<opxy::u32>(value))*1099511628211ull;};
    for(unsigned scene=0;scene<72;++scene){
        std::memset(&shared,0,sizeof shared);std::memset(voices,0,sizeof voices);std::memset(tracks,0,sizeof tracks);
        state=scene*7919+1;
        const unsigned count=1+scene%4,track=scene%8;
        opxy::i32 parameters[8]={};opxy::u32 pitch[4];
        for(unsigned k=0;k<4;++k)parameters[k]=static_cast<opxy::i32>(next()%1025*2097151u);
        if(scene%5==0)parameters[2]=0;
        track_reset(tracks[track],shared,track);
        for(unsigned v=0;v<count;++v){initialize(voices[v],shared,v+1);pitch[v]=note();}
        for(unsigned b=0;b<800;++b){
            opxy::i32 sum[128]={};
            if(scene%3==1&&b%97==0)parameters[next()&3]=static_cast<opxy::i32>(next()%1025*2097151u);
            if(scene%3==2)parameters[scene/3%4]=static_cast<opxy::i32>((next()&0xffffff)*127u);
            for(unsigned v=0;v<count;++v){
                if(b%(211+v*37)==0){start(voices[v],shared,v+1);pitch[v]=note();}
                opxy::u32 increments[64];opxy::i32 output[64];
                for(unsigned i=0;i<64;++i){
                    increments[i]=pitch[v]+((scene&8)?(b*64+i)%4096*200:0);
                    // Silence, invalid and very high pitches, whole or within a block.
                    if(scene>=60){if(b%50==7&&i>20)increments[i]=0;if(b%50==9)increments[i]=0x7c000000u+i;if(b%50==11)increments[i]=410000000u+i*1000000u;if(b%50==13)increments[i]=0xf0000000u;}
                }
                render(voices[v],shared,v+1,output,parameters,increments);
                for(unsigned i=0;i<64;++i){take(output[i]);const opxy::i32 dry=(output[i]>>8)*3;sum[2*i]+=dry;sum[2*i+1]+=dry-(dry>>3);}
            }
            track_process(tracks[track],shared,track,sum,parameters,count);
            for(unsigned i=0;i<128;++i)take(sum[i]);
        }
    }
    std::printf("output fingerprint %016llx\n",hash);
    if(hash!=0x7119414074a8e224ull){std::printf("FAIL: the sound changed\n");return 1;}
    std::printf("PASS: 72 scenes of voices and choir match the frozen sound sample for sample.\n");
}
