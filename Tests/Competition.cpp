// Deterministic comparison of the two dispatch policies in the production kernel.
#include "TideKernel.h"
#include <stdio.h>

namespace
{
using namespace tide;

// One shared input stream per trial. Clear the collector before every update so
// no interaction history or policy decision can alter the offered events.
struct Scene
{
    Tracker boats[4], dolphin, crate, swimmer;

    void record(Ocean& source, int boatCount, float t, float dt)
    {
        source.used = 0;
        for (int i=0; i<boatCount; ++i)
        {
            // Triangular tracks with staggered turns. Each lane spans 16 m at 5 m/s.
            const float u = fmodf(5*t + 7*i, 32.f);
            const float x = 8 - mag(u-16), y = 5 + 1.8f*i;
            boats[i].observe(source, Boat, x, y, source.ambient(x,y), dt);
        }
        const float a = Tau*t/3.2f;
        dolphin.observe(source, Dolphin, 7.3f, -6.8f,
                        source.ambient(7.3f,-6.8f) - 1.7f*cosf(a), dt);
        const float bx = -9.4f + .2f*sinf(.5f*a);
        crate.observe(source, Crate, bx, -7, source.ambient(bx,-7) + .14f*sinf(Tau*t/2.1f), dt);
        const float angle = 1.5f*t/1.6f;
        const float sx = -2.5f + 1.6f*cosf(angle), sy = -7 + 1.6f*sinf(angle);
        swimmer.observe(source, Swimmer, sx, sy, source.ambient(sx,sy), dt);
    }
};

// Probe rectangles are in the uniform inner grid. Check every live event's
// footprint against the other three probes, including events skipped by compose.
struct Probe
{
    int l, r, b, t;
    Probe(const Ocean& o, float x0, float x1, float y0, float y1)
        : l(o.cell(x0,false)), r(o.cell(x1,true)), b(o.cell(y0,false)), t(o.cell(y1,true)) {}
    bool overlaps(const Footprint& f) const
    {
        return l<=f.x1 && r>=f.x0 && b<=f.y1 && t>=f.y0;
    }
    bool reachesMillimetre(int side, const Vertex* mesh, const Vertex* base) const
    {
        for (int y=b; y<=t; ++y)
            for (int x=l; x<=r; ++x)
            {
                const int i = y*side + x;
                if (mag(mesh[i].z - base[i].z) >= .001f) return true;
            }
        return false;
    }
};

struct Results
{
    int dispatched[4] = {}, signal[4] = {}, together = 0;
    int visits = 0, peak = 0, skipped = 0, full = 0;

    bool observe(const Ocean& o, const Probe* probe, const Vertex* mesh, const Vertex* base)
    {
        if (o.used > o.config.slots || o.stats.visits > o.config.visits) return false;
        for (int i=0; i<o.used; ++i)
        {
            const Footprint f = o.bounds(i);
            for (int k=0; k<4; ++k)
                if (o.events[i].kind != k && f.cost && probe[k].overlaps(f)) return false;
        }
        int hits = 0;
        for (int k=0; k<4; ++k)
        {
            if (o.stats.drawn[k]) ++dispatched[k];
            if (probe[k].reachesMillimetre(o.side,mesh,base))
            {
                if (!o.stats.drawn[k]) return false;
                ++signal[k];
                ++hits;
            }
        }
        if (hits == 4) ++together;
        if (o.used == o.config.slots) ++full;
        visits += o.stats.visits;
        if (peak < o.stats.visits) peak = o.stats.visits;
        skipped += o.stats.skipped;
        return true;
    }
    void print(const char* policy, int n) const
    {
        printf("  %-10s dispatch%%",policy);
        for (int count : dispatched) printf(" %5.1f",100.0*count/n);
        printf(" | >=1mm%%");
        for (int count : signal) printf(" %5.1f",100.0*count/n);
        printf(" | all4%% %5.1f | visits avg %.1f peak %d | full%% %.1f | skipped/update %.2f\n",
               100.0*together/n, double(visits)/n, peak, 100.0*full/n, double(skipped)/n);
    }
};

bool runTrial(int level, int boatCount)
{
    const Profile p = quality(level);
    const int hz = int(p.hz), warmup = 16*hz/5, n = 16*hz;
    const float dt = 1/p.hz;
    Spectrum sea;
    Scene scene;
    Ocean source, modes[2];
    source.init(p);
    modes[0].init(p);
    modes[1].init(p);
    modes[0].protect = false;
    modes[1].protect = true;
    const Probe probe[4] = {
        {source,-12,12,3,12}, {source,2.5f,12,-12,-3},
        {source,-12,-7.8f,-12,-3}, {source,-6,.5f,-12,-3}
    };
    static Vertex base[MaxSide*MaxSide], mesh[MaxSide*MaxSide];
    Results result[2];
    float expiry[4] = {};
    int offered[4] = {};
    for (int frame=0; frame<warmup+n; ++frame)
    {
        const float t = frame*dt;
        source.advance(sea,frame ? dt : 0);
        scene.record(source,boatCount,t,dt);
        if (source.used >= p.slots) return false; // collector must never saturate
        for (int i=0; i<source.used; ++i)
        {
            const Event& e = source.events[i];
            expiry[e.kind] = bigger(expiry[e.kind], t + e.life - e.age);
            if (frame >= warmup) ++offered[e.kind];
        }
        if (frame >= warmup)
        {
            // Check the common denominator before either policy filters events.
            for (float end : expiry) if (end <= t) return false;
            source.base(base);
        }
        for (int m=0; m<2; ++m)
        {
            Ocean& o = modes[m];
            o.advance(sea,frame ? dt : 0);
            for (int i=0; i<source.used; ++i) o.emit(source.events[i]);
            o.compose(mesh);
            if (frame >= warmup && !result[m].observe(o,probe,mesh,base)) return false;
        }
    }
    printf("P%d boats=%d hz=%d updates=%d slots=%d visitsCap=%d offered=%d/%d/%d/%d\n",
           level,boatCount,hz,n,p.slots,p.visits,offered[0],offered[1],offered[2],offered[3]);
    result[0].print("strength",n);
    result[1].print("protected",n);
    return true;
}
}

int main()
{
    puts("Order: boat / dolphin / crate / swimmer. Warm-up 3.2 s, measured 16 s.");
    for (int level=0; level<3; ++level)
        for (int boats=1; boats<=4; boats+=3)
            if (!runTrial(level,boats))
            {
                fprintf(stderr,"Trial invariant failed: profile=%d boats=%d\n",level,boats);
                return 1;
            }
    return 0;
}
