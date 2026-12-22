// Per-block host cost of one fresh note, scaled by the SDK's reference loop
// (tooling/cpu.py) to estimated Blackfin instructions. Offline tool; arguments:
// note vowel voice cast effort move. Not a device measurement.
#include "engine.cpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
static double reference_ns(){
    static opxy::i32 table[256], output[64];
    for (int i = 0; i < 256; ++i) table[i] = (i < 128 ? i : 255 - i) * 16777216 - 1073741824;
    opxy::u32 phase = 0; opxy::i32 low = 0; volatile opxy::i32 sink = 0; double best = 1e30;
    for (int run = 0; run < 7; ++run) {
        const auto begin = std::chrono::steady_clock::now();
        for (int block = 0; block < 20000; ++block) {
            for (int i = 0; i < 64; ++i) { phase += 42852281u; low += (table[phase >> 24] - low) >> 4; output[i] = low; }
            sink = sink + output[block & 63];
        }
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
        if (ns < best) best = ns;
    }
    return best / 20000;
}
const int V=256, BLOCKS=48;
static troupe::Voice voices[V];
static troupe::Shared* shared;
int main(int argc,char** argv){
    const int midi=argc>1?atoi(argv[1]):69;
    opxy::i32 parameters[8]={0};
    // vowel, register, ensemble, breath
    const double p[4]={argc>2?atof(argv[2]):.5,argc>3?atof(argv[3]):.55,argc>4?atof(argv[4]):.45,argc>5?atof(argv[5]):.5};
    for(int i=0;i<4;++i)parameters[i]=static_cast<opxy::i32>(p[i]*2147483647.0);
    const int move=argc>6?atoi(argv[6]):0; // 1: change vowel at block 24
    opxy::u32 pitch[64];
    const double hz=440.0*pow(2.0,(midi-69)/12.0);
    for(unsigned i=0;i<64;++i)pitch[i]=static_cast<opxy::u32>(hz/44100.0*4294967296.0);
    shared=new troupe::Shared[V];
    static opxy::i32 output[64];
    volatile opxy::i32 sink=0;
    const double ref=reference_ns();
    std::vector<std::vector<double>> times(BLOCKS);
    for(int rep=0;rep<41;++rep){
        memset(shared,0,sizeof(troupe::Shared)*V);memset(voices,0,sizeof voices);
        for(int v=0;v<V;++v){troupe::initialize(voices[v],shared[v],v+1);troupe::start(voices[v],shared[v],v+1);}
        for(int b=0;b<BLOCKS;++b){
            opxy::i32 local[8];memcpy(local,parameters,sizeof local);
            if(move&&b>=24)local[0]=static_cast<opxy::i32>(.37*2147483647.0);
            const auto begin=std::chrono::steady_clock::now();
            for(int v=0;v<V;++v){troupe::render(voices[v],shared[v],v+1,output,local,pitch);sink=sink+output[b&63];}
            times[b].push_back(std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-begin).count()/V);
        }
    }
    double total=0,peak=0;
    printf("note %d  vowel %.2f voice %.2f cast %.2f effort %.2f  (reference %.1f ns = 590 instr)\n",midi,p[0],p[1],p[2],p[3],ref);
    for(int b=0;b<BLOCKS;++b){
        std::sort(times[b].begin(),times[b].end());
        const double instr=times[b][times[b].size()/4]/ref*590; // lower quartile
        total+=instr;if(instr>peak)peak=instr;
        printf("%s%5.0f",b%16?" ":"\n  ",instr);
    }
    printf("\n  mean %.0f  peak %.0f\n",total/BLOCKS,peak);
    delete[] shared;return 0;
}
