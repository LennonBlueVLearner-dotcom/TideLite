#include "TideKernel.h"
#include <stdio.h>
#include <stdlib.h>
#include <chrono>
#include <initializer_list>

using namespace tide;
static Vertex field[MaxSide*MaxSide];
static int checks = 0;
#define REQUIRE(c) do { ++checks; if (!(c)) { printf("FAIL %d: %s\n",__LINE__,#c); exit(1); } } while(0)

static void flat(Ocean& o, int level=1)
{
    o.init(quality(level));
    Spectrum waves; waves.count=0;
    o.advance(waves,0);
}
static void stimuli()
{
    Ocean o;
    flat(o);
    Tracker b,d,c,s;
    Spectrum calm; calm.count=0;
    for (int i=0; i<120; ++i)
    {
        b.observe(o,Boat,0,0,0,.05f);
        d.observe(o,Dolphin,0,1,.04f*sinf(float(i)),.05f);
        c.observe(o,Crate,0,0,0,.05f);
        s.observe(o,Swimmer,0,0,0,.05f);
    }
    REQUIRE(o.used==0);
    b.observe(o,Boat,1,0,0,.1f);
    REQUIRE(o.used==1 && o.events[0].kind==Boat);
    o.compose(field);
    float a=0,h=0;
    REQUIRE(o.sample(field,-.32f,.64f,a) && o.sample(field,-.32f,-.64f,h));
    REQUIRE(a>.03f && mag(a-h)<.00001f);
    b.observe(o,Boat,-6,0,0,.05f);
    REQUIRE(o.used==1);
    for (int i=0; i<90; ++i) { o.advance(calm,.05f); b.observe(o,Boat,-6,0,0,.05f); }
    REQUIRE(!o.used);
    d.observe(o,Dolphin,0,1,.38f,.05f);
    REQUIRE(o.used==1 && o.events[0].amplitude<0);
    d.observe(o,Dolphin,0,1,.42f,.1f);
    d.observe(o,Dolphin,.1f,1,-.3f,.1f);
    REQUIRE(o.used==2 && o.events[1].amplitude>-o.events[0].amplitude);
    REQUIRE(o.events[1].x>0 && o.events[1].x<.1f);
    c.observe(o,Crate,0,0,-.05f,.1f);
    REQUIRE(o.used==3 && o.events[2].kind==Crate);
    for (int i=1; i<=8; ++i) s.observe(o,Swimmer,i*.1f,0,0,.1f);
    REQUIRE(o.used==5 && o.events[3].y*o.events[4].y<0);
    b.observe(o,Boat,-5,0,0,.1f);
    o.compose(field);
    for (int k=0; k<4; ++k) REQUIRE(o.stats.drawn[k]>0);
    o.advance(calm,4); o.compose(field);
    for (int i=0;i<o.side*o.side;++i) REQUIRE(field[i].z==0 && field[i].foam==0);
    flat(o);
    Tracker dry;
    for(int i=0;i<30;++i) dry.observe(o,Boat,.2f*i,0,1,.05f);
    REQUIRE(!o.used);
    REQUIRE(!o.emit({static_cast<Kind>(5),0,0,1,0,1,0,1,1,1}));
    REQUIRE(!o.sample(field,NAN,0,a));
    for (int hz : {20, 30, 60, 120})
    {
        flat(o); Tracker ship;
        for(int i=0; i<=hz*2; ++i) ship.observe(o,Boat,-6+6.f*i/hz,0,0,1.f/hz);
        REQUIRE(o.used==13);
    }
    flat(o);
    Tracker turbo;
    turbo.observe(o,Boat,0,0,0,.2f,1,.5f);
    turbo.observe(o,Boat,7,0,0,.2f,1,.5f);
    REQUIRE(o.used==8 && o.events[7].x>5.9f);
    o.follow(100,100);
    REQUIRE(!o.used);
}

static void verifyGrid(int level)
{
    Ocean o; o.init(quality(level)); Spectrum waves;
    o.advance(waves,.1f); o.follow(2.95f,-1.4f);
    o.compose(field);
    const int n=o.side;
    const int mid=n/2;
    for (int y=Border; y<n-Border; ++y)
        for (int x=Border; x<n-Border; ++x)
            REQUIRE(mag(o.ambient(o.axis[x]+o.centerX,o.axis[y]+o.centerY)-field[x+y*n].z)<.00001f);
    float h=0;
    REQUIRE(!o.sample(field,o.centerX+o.extent+1,0,h));
    Vertex* v=field+mid*(n+1);
    REQUIRE(o.sample(field,o.centerX+.8f*o.config.step,o.centerY+.6f*o.config.step,h));
    REQUIRE(mag(h-(.4f*v[1+n].z+.2f*v[n].z+.4f*v[1].z))<.00001f);
    REQUIRE(o.sample(field,0,0,h));
    o.follow(-2,1);
    o.compose(field);
    float moved=0; REQUIRE(o.sample(field,0,0,moved) && mag(h-moved)<.00001f);
    for(int i=0;i<500;++i)
    {
        const float f=float(i);
        o.advance(waves,.025f);
        o.emit({Kind(i%4),8*sinf(f*.1f),9*cosf(f*.32f),1,0,.1f,.02f,2.2f,1.5f,.4f});
        o.compose(field);
        REQUIRE(o.used<=o.config.slots && o.stats.visits<=o.config.visits);
        if (i%20==0) for (int j=0; j<n*n; ++j)
        {
            const Vertex& p=field[j];
            REQUIRE(mag(sq(p.nx)+sq(p.ny)+sq(p.nz)-1)<.00001f && p.nz>0 && p.foam>=0 && p.foam<=1);
        }
    }
    o.config.visits=0;
    o.compose(field);
    REQUIRE(o.stats.visits==0 && o.stats.skipped>0);
}

static int compareTime(const void* a,const void* b)
{
    double x=*(const double*)a, y=*(const double*)b;
    return (x>y)-(x<y);
}
static void bench(int level)
{
    using Clock=std::chrono::steady_clock;
    Ocean o; o.init(quality(level));
    Tracker track[4]; Spectrum sea;
    const float dt=1/o.config.hz;
    const int count=1600;
    double timings[count];
    volatile float digest=0;
    int peak=0, total=0;
    for(int frame=-200;frame<count;++frame)
    {
        const auto start=Clock::now();
        const float t=float(frame)*dt;
        o.advance(sea,dt);
        for (int i=0;i<4;++i)
        {
            float x=i==0? 8*sinf(.8f*t) : i==1?4*sinf(t) : i==2?.25f*sinf(t):4*sinf(.37f*t);
            float y=float(i)*4-6;
            float z=o.ambient(x,y)+(i==1?1.4f*sinf(t*3):i==2?.12f*sinf(2.4f*t):0);
            track[i].observe(o,Kind(i),x,y,z,dt);
        }
        o.compose(field);
        const auto stop=Clock::now();
        if (frame>=0)
        {
            timings[frame]=std::chrono::duration<double,std::micro>(stop-start).count();
            if (o.stats.visits>peak) peak=o.stats.visits;
            total+=o.stats.visits;
        }
        digest+=field[(frame+200)*101%(o.side*o.side)].nz;
    }
    qsort(timings,count,sizeof(double),compareTime);
    printf("tier=%d side=%d vertexBytes=%d samples=%d p50_us=%.2f p95_us=%.2f visits_avg=%.1f peak=%d checksum=%.3f\n",
        level,o.side,int(sizeof(Vertex))*o.side*o.side,count,timings[count/2-1],timings[count*95/100-1],
        double(total)/count,peak,float(digest));
}
int main()
{
    stimuli();
    for (int i=0;i<3;++i) verifyGrid(i);
    printf("PASS %d assertions. Ocean state: %d bytes\n",checks,int(sizeof(Ocean)));
    for (int i=0;i<3;++i) bench(i);
}
