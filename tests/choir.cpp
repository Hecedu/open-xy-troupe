// The choir stage on its own: bypass, tail, limits, level, width and smoothness.
#include "engine.cpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
static troupe::Shared shared;
static void fail(const char* why){std::printf("FAIL: %s\n",why);std::exit(1);}
static opxy::i32 word(double x){return static_cast<opxy::i32>(x*2147483647.0);}
struct Stage{
    troupe::TrackState state;opxy::i32 parameters[8];
    Stage(double cast,unsigned track=0){std::memset(this,0,sizeof *this);parameters[2]=word(cast);troupe::track_reset(state,shared,track);}
    void run(opxy::i32* sum){troupe::track_process(state,shared,0,sum,parameters,1);}
};
int main(){
    static_assert(sizeof(troupe::TrackState)==2232,"declared stage size");
    opxy::i32 sum[128],kept[128];unsigned random=1;
    const auto noise=[&](double peak){random=random*1664525u+1013904223u;return static_cast<opxy::i32>((static_cast<double>(random>>8)/8388608.0-1)*peak);};
    {Stage s(0);for(int b=0;b<200;++b){for(int i=0;i<128;++i)kept[i]=sum[i]=noise(2147483000.0);s.run(sum);if(std::memcmp(sum,kept,sizeof sum))fail("zero Cast is not exact");}}
    // Full-scale abuse: defined arithmetic only (UBSan), any track and Cast.
    for(unsigned track=0;track<8;++track){Stage s(track/7.0,track);for(int b=0;b<4000;++b){if(b%500>400)s.parameters[2]=word((b%7)/7.0);for(int i=0;i<128;++i)sum[i]=b%3?(b&4?2147483647:-2147483647-1):noise(2147483000.0);s.run(sum);}
        // The tail ends in exact silence within the declared 1024 frames.
        for(int b=0;b<40;++b){std::memset(sum,0,sizeof sum);s.run(sum);if(b>=16)for(int i=0;i<128;++i)if(sum[i])fail("tail outlasts its declaration");}}
    // Loudness across Cast, for a noise band in both channels, and the width it opens.
    double reference=0;
    for(int step=0;step<=4;++step){
        Stage s(step/4.0);double power=0,left=0,right=0,cross=0;double low=0;
        for(int b=0;b<6000;++b){
            for(int i=0;i<64;++i){low+=(noise(4e6)-low)*.2;sum[2*i]=sum[2*i+1]=static_cast<opxy::i32>(low);}
            s.run(sum);
            if(b>400)for(int i=0;i<64;++i){const double l=sum[2*i],r=sum[2*i+1];power+=l*l+r*r;left+=l*l;right+=r*r;cross+=l*r;}
        }
        if(!step)reference=power;
        const double db=10*std::log10(power/reference),alike=cross/std::sqrt(left*right),balance=10*std::log10(left/right);
        std::printf("Cast %3d%%: %+.2f dB, left/right correlation %.2f, balance %+.2f dB\n",step*25,db,alike,balance);
        if(std::fabs(db)>1.5||std::fabs(balance)>.75)fail("level or balance drifts with Cast");
        if(step==4&&alike>.75)fail("full choir is too narrow");
    }
    // Detune: the fastest any singer's delay moves, as a pitch shift.
    {Stage s(1);double most=0;for(int b=0;b<40000;++b){opxy::i32 was[4];std::memcpy(was,s.state.delay,sizeof was);std::memset(sum,0,sizeof sum);s.run(sum);
        for(int j=0;j<4;++j){const double cents=1200*std::log2(1+std::fabs((s.state.delay[j]-was[j])/65536.0/64));if(cents>most)most=cents;
            if(s.state.delay[j]<128*65536||s.state.delay[j]>(1024-65)*65536)fail("delay leaves the line");}}
        std::printf("largest detune %.1f cents\n",most);if(most>16)fail("too much detune");}
    // A sine through a sudden Cast sweep must stay smooth: no step beyond the sine's own.
    {Stage s(0);double phase=0,most=0;opxy::i32 last=0;for(int b=0;b<3000;++b){s.parameters[2]=(b/200)%2?2147483647:0;
        for(int i=0;i<64;++i){phase+=2*M_PI*220/44100;sum[2*i]=sum[2*i+1]=static_cast<opxy::i32>(4e6*std::sin(phase));}
        s.run(sum);for(int i=0;i<64;++i){const double d=std::fabs(static_cast<double>(sum[2*i])-last);if(d>most)most=d;last=sum[2*i];}}
        const double own=4e6*2*M_PI*220/44100;std::printf("largest step %.2f of the sine's own\n",most/own);if(most>own*2)fail("Cast change clicks");}
    // Skipping silence changes nothing: a stage told of no voice against one that always works.
    unsigned skipped=0;
    for(unsigned scene=0;scene<60;++scene){Stage s((scene%4)/3.0,scene%8),worked((scene%4)/3.0,scene%8);
        for(int b=0;b<1200;++b){const int part=b/(20+static_cast<int>(scene))%3;const unsigned voices=part==0;
            if(b%150==149)s.parameters[2]=worked.parameters[2]=word((b/150)%5/4.0);
            for(int i=0;i<128;++i)kept[i]=sum[i]=voices?noise(3e8):part==2&&b%7==0&&i==9?3:0;
            skipped+=!voices&&s.state.quiet>=16;
            troupe::track_process(s.state,shared,0,sum,s.parameters,voices);troupe::track_process(worked.state,shared,0,kept,worked.parameters,1);
            if(std::memcmp(sum,kept,sizeof sum)||s.state.mix!=worked.state.mix)fail("skipped silence is not exact");}}
    if(skipped<10000)fail("silence is never skipped");
    std::printf("PASS: choir bypass, skipped silence, tail, full-scale limits, level, balance, width, detune and smooth control.\n");
}
