// Prepared waves for keys read from standard input, as raw little-endian i16.
// Each line: type level pitch pitch_mix vowel vowel_mix. Offline tool.
#include "engine.cpp"
#include <cstdio>
int main(){
    static troupe::RenderVoice state;
    unsigned type,level,pitch,pitch_mix,vowel,vowel_mix;
    while(std::scanf("%u %u %u %u %u %u",&type,&level,&pitch,&pitch_mix,&vowel,&vowel_mix)==6){
        const troupe::WaveKey key={type|(level<<8),pitch,pitch_mix,vowel,vowel_mix};
        troupe::build_wave(state,key,state.tables[0]);
        std::fwrite(state.tables[0],2,256,stdout);
    }
    return 0;
}
