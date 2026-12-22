// Dry engine renders of a fixed set of musical cases, as raw little-endian i16.
// Built once against this engine and once against the bank reference.
#include "engine.cpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
static troupe::Voice voice;
static troupe::Shared shared;
static const int blocks=862; // 1.25 s
int main(int argc,char** argv){
    const bool moving=argc>1&&std::atoi(argv[1]);
    static const int notes[4]={36,54,72,90};
    int index=0;
    for(int type=0;type<10;++type)for(int note=0;note<4;++note)for(int cast=0;cast<2;++cast,++index){
        std::memset(&voice,0,sizeof voice);std::memset(&shared,0,sizeof shared);
        const opxy::u32 owner=static_cast<opxy::u32>(index%27+1);
        troupe::initialize(voice,shared,owner);troupe::start(voice,shared,owner);
        const double hz=440.0*std::pow(2.0,(notes[note]-69)/12.0);
        opxy::u32 pitch[64];
        for(unsigned i=0;i<64;++i)pitch[i]=static_cast<opxy::u32>(hz/44100.0*4294967296.0);
        for(int block=0;block<blocks;++block){
            const double t=static_cast<double>(block)/blocks;
            opxy::i32 parameters[8]={0};
            const double vowel=moving?(index%2?t:1-t):.5,effort=moving?.25+.5*t:.5;
            parameters[0]=static_cast<opxy::i32>(vowel*2147483647.0);
            parameters[1]=static_cast<opxy::i32>((type+.5)/10*2147483647.0);
            parameters[2]=cast?2147483647:0;
            parameters[3]=static_cast<opxy::i32>(effort*2147483647.0);
            opxy::i32 output[64];
            troupe::render(voice,shared,owner,output,parameters,pitch);
            opxy::i16 samples[64];
            for(unsigned i=0;i<64;++i)samples[i]=static_cast<opxy::i16>(output[i]/65536);
            std::fwrite(samples,2,64,stdout);
        }
    }
    return 0;
}
