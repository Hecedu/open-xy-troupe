#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include "engine.cpp"
static void require(bool ok,const char* message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);}}
int main(){
    using namespace troupe;
    // Finished waves by exact key: oldest unheld entry reused first, held ones never.
    static PreparedCache cache={};static RenderVoice scratch={};alignas(4) opxy::i16 wave[256];
    opxy::u8 held=0,held_too=0;
    for(unsigned id=0;id<200;++id){
        WaveKey key={id/29,id%29,0,id%5,0};
        require(!find_wave(cache,key),"A key never prepared is not found");
        const opxy::u32 entry=claim_wave(cache);
        require(entry>=1&&entry<=wave_entries&&cache.next<wave_entries,"Bounded completed-wave storage");
        require(entry!=held&&entry!=held_too,"A wave some note plays is never overwritten");
        require(!find_wave(cache,key),"A claimed entry offers no unfinished wave");
        build_wave(scratch,key,wave);build_wave(scratch,key,cache.waves[entry-1]);publish_wave(cache,entry,key);
        require(find_wave(cache,key)==entry&&std::equal(wave,wave+256,cache.waves[entry-1])&&cache.waves[entry-1][256]==wave[0],"Exact key and wave after wraparound, first sample repeated");
        WaveKey neighbor=key;neighbor.pitch_mix=1;
        require(!find_wave(cache,neighbor),"Fractional pitch is part of the immutable key");
        neighbor=key;neighbor.vowel_mix=1;
        require(!find_wave(cache,neighbor),"Fractional vowel is part of the immutable key");
        neighbor=key;neighbor.type|=256;
        require(!find_wave(cache,neighbor),"Cast is part of the immutable key");
        if(id==10)hold_wave(cache,held,entry);
        if(id==20)hold_wave(cache,held_too,entry);
        if(id==150){hold_wave(cache,held,0);require(!held,"A released name holds nothing");}
    }
    require(cache.holders[held_too-1]==1,"One holder counted once");
    Shared shared={};Voice voices[24]={};int p[8]={794568949,1181116006,0,1073741824},out[64];unsigned pitch[64];
    unsigned hits=0,cold_slices=0;
    for(unsigned bar=0;bar<16;++bar){
        for(unsigned n=0;n<24;++n)start(voices[n],shared,n+1);
        for(unsigned block=0;block<96;++block)for(unsigned n=0;n<24;++n){
            p[1]=static_cast<int>((2*(n%10)+1)*2147483647LL/20);
            std::fill(pitch,pitch+64,bank_pitch[3+n%20]+123456);
            render(voices[n],shared,n+1,out,p,pitch);
            auto* state=shared.voices.get(n+1,voices[n].lease);require(state!=nullptr,"Retain all 24 sounding notes");
            if(state->building&&state->active<2){
                if(state->cached_build)++hits;
                else{require(bar==0,"Repeated bars bypass every preparation");++cold_slices;}
            }
            // What the holder counts say is what the notes name.
            if(n==23&&block%16==0){
                unsigned names[wave_entries]={};
                for(auto& pair:shared.prepared.used)for(auto name:pair)if(name)++names[name-1];
                for(unsigned entry=0;entry<wave_entries;++entry)require(names[entry]==shared.prepared.holders[entry],"Holder counts match the notes");
            }
            if(bar&&block==1)require(state->building&&state->cached_build&&state->cursor==1,"Warm notes find their finished wave at their second callback, without preparing again");
            for(int value:out)require(value>=-805306368&&value<=805306368,"Original declared output peak");
        }
    }
    require(cold_slices>0&&hits>5000,"Both cold construction and repeated cached preparations are exercised");
    std::printf("PASS: exact keyed waves, eviction and holders; 16 bars x24 notes; %u cold slices and %u cached slices with preserved timing.\n",cold_slices,hits);
}
