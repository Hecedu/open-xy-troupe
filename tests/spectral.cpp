#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include "engine.cpp"
// The spectral preparation: stored data bounds, no 16-bit overflow anywhere
// in the transform, the same wave under every callback budget, completion
// inside the six-callback (new note) and sixteen-callback (morph) windows,
// and a frozen fingerprint of every authored anchor.
static void require(bool ok,const char* message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);}}
using namespace troupe;
static int largest=0;
static void track(const int* z){for(unsigned i=0;i<256;++i)largest=std::max(largest,std::abs(z[i]));}
// The same arithmetic as spectral.h in 32-bit storage: equal output with every
// intermediate inside i16 proves the in-place 16-bit transform never wraps.
static void wide_wave(const WaveKey& key,int* z){
    int spectrum[128]={};unsigned harmonics=0;
    for(unsigned index=0;index<20;++index){
        unsigned table=0;const opxy::u32 gain=stream_gain(key,index,table);
        if(!gain)continue;
        require(table<spectral_tables,"Weighted streams stay inside the authored anchors");
        harmonics=std::max(harmonics,accumulate(spectrum,table,gain));
    }
    std::fill(z,z+256,0);
    for(unsigned h=0;h<harmonics;++h){
        require(spectrum[h]>=0,"Weighted harmonic sums stay below 2^31");
        const int a=(spectrum[h]+65536)>>17;
        for(unsigned part=0;part<2;++part)for(unsigned axis=0;axis<2;++axis)
            z[spectral_bin[h][part]+axis]+=(a*spectral_twist[key.type&255][h][part*2+axis])>>15;
    }
    track(z);
    for(unsigned half=1;half<128;half*=2){
        for(unsigned group=0;group<128;group+=2*half)for(unsigned column=0;column<half;++column){
            int* a=z+2*(group+column);int* b=a+2*half;int tr,ti;
            if(half==1||(half==2&&column==0)){tr=b[0];ti=b[1];}
            else if(half==2){tr=-b[1];ti=b[0];}
            else{
                const int c=sine[column*(128/half)+64],s=sine[column*(128/half)];
                tr=(b[0]*c>>15)-(b[1]*s>>15);ti=(b[1]*c>>15)+(b[0]*s>>15);
            }
            const int ar=a[0],ai=a[1];
            a[0]=ar+tr;a[1]=ai+ti;b[0]=ar-tr;b[1]=ai-ti;
        }
        track(z);
    }
}
static unsigned fingerprint=2166136261u,waves=0,slowest_cold=0,slowest_morph=0;
static int peak=0;
static void check(const WaveKey& key,bool anchor,bool hash){
    static RenderVoice whole,sliced;alignas(4) static opxy::i16 table[256],scratch[256];
    int wide[256];
    build_wave(whole,key,table);
    wide_wave(key,wide);
    long long sum=0;
    for(unsigned i=0;i<256;++i){
        require(table[i]==wide[i],"16-bit in-place transform equals the 32-bit reference");
        peak=std::max(peak,std::abs(wide[i]));sum+=wide[i];
        if(hash)fingerprint=(fingerprint^static_cast<unsigned>(wide[i]&65535))*16777619u;
    }
    require(sum>-256&&sum<256,"Prepared waves carry no DC");
    for(unsigned mode=anchor?0:1;mode<2;++mode){
        // Scribble on the scratch table first: nothing may depend on its old contents.
        for(unsigned i=0;i<256;++i)scratch[i]=static_cast<opxy::i16>(i*257);
        build_begin(sliced);
        unsigned calls=1;
        while(!build_step(sliced,key,scratch,mode?build_morph(key):build_cold(key))){++calls;require(calls<64,"Preparation terminates");}
        require(std::equal(table,table+256,scratch),"Every callback budget prepares the identical wave");
        if(mode){slowest_morph=std::max(slowest_morph,calls);require(calls<=16,"Every morph is ready by its sixteenth callback");}
        else{slowest_cold=std::max(slowest_cold,calls);require(calls<cold_callbacks,"Every new note's anchor is ready by its sixth callback, the first preparing nothing");}
    }
    ++waves;
}
int main(){
    unsigned bytes=0;
    for(unsigned table=0;table<spectral_tables;++table){
        require(spectral_offset[table]==bytes&&spectral_count[table]<=127,"Contiguous harmonic streams of at most 127 harmonics");
        bytes+=spectral_count[table];
        require(spectral_count[table]<=harmonic_limit[table/5%29]&&(table/5%29==0||harmonic_limit[table/5%29]<=harmonic_limit[table/5%29-1]),"The budget knows the most harmonics of every pitch");
        require(spectral_count[table]>0&&spectral_gain[table]>0,"Every authored anchor has sound");
    }
    require(bytes==sizeof spectral_bytes,"Harmonic data is exactly the sum of its streams");
    for(unsigned h=0;h<127;++h)for(unsigned part=0;part<2;++part)
        require(spectral_bin[h][part]<=254&&!(spectral_bin[h][part]&1),"Rotation targets are complex slots of the 256-sample table");
    // Every authored anchor, solo and under full Cast.
    for(unsigned level=0;level<=256;level+=256)for(unsigned type=0;type<10;++type)for(unsigned pitch=0;pitch<29;++pitch)for(unsigned vowel=0;vowel<5;++vowel){
        const WaveKey key={type|(level<<8),pitch,0,vowel,0};check(key,level==0,true);
    }
    // The centre of every pitch/vowel cell, where all twenty streams contribute.
    for(unsigned level=0;level<=256;level+=128)for(unsigned type=0;type<10;++type)for(unsigned pitch=0;pitch<28;++pitch)for(unsigned vowel=0;vowel<4;++vowel){
        const WaveKey key={type|(level<<8),pitch,128,vowel,16384};check(key,false,false);
    }
    // Arbitrary keys, including the extreme mixes key_for can produce.
    unsigned random=0x2545f491u;
    for(unsigned n=0;n<6000;++n){
        random=random*1664525u+1013904223u;const unsigned a=random>>8;
        random=random*1664525u+1013904223u;const unsigned b=random>>8;
        const unsigned pitch=a%29,vowel=(a>>5)%5;
        const unsigned pitch_mix=pitch==28?0:n%7==0?255:(a>>9)%256,vowel_mix=vowel==4?0:n%5==0?32767:b%32768;
        const WaveKey key={(b>>15)%10|(((a>>17)%257)<<8),pitch,pitch_mix,vowel,vowel_mix};check(key,false,false);
    }
    require(largest<32768,"Every transform intermediate fits 16 bits");
    require(peak<=30720,"Prepared waves, at 15/4 of their amplitude, keep the authored 14-bit peak");
    std::printf("PASS: %u prepared waves equal their 32-bit reference; largest intermediate %d, peak %d; anchors ready in at most %u callbacks, morphs in %u; anchor fingerprint %08x.\n",
        waves,largest,peak,slowest_cold,slowest_morph,fingerprint);
    require(fingerprint==0x0b69bb59u,"Frozen fingerprint of all 2,900 authored anchors (lead and full Cast)");
}
