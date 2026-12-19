#pragma once
// Pure C++17, no engine dependency. SI units. Call from a single thread.
#if defined(__wasm__)
extern "C" float sinf(float);
extern "C" float cosf(float);
#define TIDE_SQRT __builtin_sqrtf
#define TIDE_FLOOR __builtin_floorf
#else
#include <math.h>
#define TIDE_SQRT sqrtf
#define TIDE_FLOOR floorf
#endif

namespace tide
{
constexpr int MaxEvents = 48, MaxBands = 8, Border = 8, MaxSide = 129 + 2 * Border;
constexpr float Tau = 6.28318530718f;
inline float bigger(float a, float b) { return a > b ? a : b; }
inline float smaller(float a, float b) { return a < b ? a : b; }
inline float limit(float a, float lo, float hi) { return smaller(hi, bigger(lo, a)); }
inline float sat(float a) { return limit(a, 0, 1); }
inline float mag(float a) { return a > 0 ? a : -a; }
inline float sq(float a) { return a*a; }
inline float wrap(float a) { return a - TIDE_FLOOR(a/Tau)*Tau; }

enum Kind : int { Boat, Dolphin, Crate, Swimmer };
struct Profile
{
    int cells, slots, visits;
    float step, hz;
};
inline Profile quality(int level)
{
    if (level <= 0) return {64, 16, 2400, .40f, 20};
    if (level == 1) return {96, 28, 6200, .32f, 25};
    return {128, 48, 14500, .25f, 30};
}

struct Band
{
    float amplitude, length, degrees, speed, phase;
};
struct Spectrum
{
    Band layers[MaxBands] = {
        {.16f, 12, 17, 1, 0}, {.08f, 6.6f, -41, .91f, 1.2f},
        {.042f, 3.8f, 78, 1.08f, 3.2f}, {.022f, 2.4f, 9, .95f, 5.1f}};
    int count = 4;
    float scale = 1, stretch = 1, turn = 0, rate = 1;
};
struct Harmonic { float a, kx, ky, phase, length; };
struct Vertex { float z, nx, ny, nz, foam; };
struct Event
{
    Kind kind;
    float x, y, dx, dy; // Direction is a unit vector, positions are anchored in the sea frame.
    float amplitude, age, life, speed, size;
    float strength() const { return mag(amplitude)*sq(sat(1-age/life)); }
};
struct Stats
{
    int visits = 0, skipped = 0, drawn[4] = {}, active[4] = {};
};
struct Footprint
{
    int slot, x0, x1, y0, y1, cost;
    float radius, width, score;
    bool chosen;
};

struct Ocean
{
    Profile config = quality(0);
    int side = 0, used = 0, bands = 0;
    bool protect = true;
    float centerX = 0, centerY = 0, extent = 0;
    float axis[MaxSide] = {}, invSpan[MaxSide] = {}, edge[MaxSide] = {};
    float clockPhase[MaxBands] = {};
    Harmonic waves[MaxBands] = {};
    Event events[MaxEvents] = {};
    Stats stats;

    void init(Profile p)
    {
        p.cells = int(limit(float(p.cells), 16, 128)) & ~1;
        p.step = limit(p.step, .15f, 1);
        p.slots = int(limit(float(p.slots), 4, float(MaxEvents)));
        p.visits = int(limit(float(p.visits), 0, 100000));
        config = p;
        side = p.cells + 1 + 2*Border;
        used = bands = 0;
        stats = Stats{};
        for (float& angle : clockPhase) angle = 0;
        centerX = centerY = 0;
        extent = p.cells*.5f*p.step;
        // Eight shared rows per edge take the same surface out to the horizon.
        const float offsets[Border] = {1.5f, 4, 9, 20, 50, 140, 500, 2400};
        for (int i=0; i<side; ++i)
        {
            int k = i - side/2;
            int d = (k < 0 ? -k : k) - p.cells/2;
            axis[i] = d<=0 ? k*p.step : (k<0 ? -1 : 1)*(extent+p.step*offsets[d-1]);
            edge[i] = sat(float(-d)/3);
        }
        for (int i=0; i<side; ++i)
            invSpan[i] = 1/(axis[i+1<side ? i+1 : i] - axis[i>0 ? i-1 : i]);
    }
    void follow(float x, float y)
    {
        if (!(mag(x)<=1e6f && mag(y)<=1e6f)) return;
        if (mag(x-centerX)>2*extent+12 || mag(y-centerY)>2*extent+12) used=0;
        centerX = TIDE_FLOOR(x/config.step+.5f)*config.step;
        centerY = TIDE_FLOOR(y/config.step+.5f)*config.step;
    }
    void advance(const Spectrum& sea, float dt)
    {
        dt = bigger(0,dt);
        for (int i=used-1; i>=0; --i)
        {
            events[i].age += dt;
            if (events[i].age >= events[i].life) { --used; events[i]=events[used]; }
        }
        bands = int(limit(float(sea.count),0,float(MaxBands)));
        for (int j=0; j<bands; ++j)
        {
            const Band& b = sea.layers[j];
            const float l = limit(b.length*sea.stretch, 4*config.step, 500);
            const float k = Tau/l;
            const float angle = (b.degrees+sea.turn)*(Tau/360);
            clockPhase[j] = wrap(clockPhase[j] - TIDE_SQRT(9.81f*k)*b.speed*sea.rate*dt);
            waves[j] = {limit(b.amplitude*sea.scale, 0, 5), k*cosf(angle), k*sinf(angle),
                        b.phase+clockPhase[j],l};
        }
    }
    float ambient(float x, float y) const
    {
        float h = 0;
        for (int j=0; j<bands; ++j)
        {
            const Harmonic& w = waves[j];
            h += w.a*sinf(w.kx*x+w.ky*y+w.phase);
        }
        return h;
    }

    // At saturation a class can reclaim a borrowed slot. No permanently empty quotas.
    bool emit(Event e)
    {
        if (static_cast<unsigned>(e.kind)>=4 ||
            !(e.life<=30 && e.age>=0 && e.age<e.life && mag(e.amplitude)>=.0001f &&
              mag(e.amplitude)<=5 && mag(e.x-centerX)<=extent+2 && mag(e.y-centerY)<=extent+2 &&
              e.size>=0 && e.size<=20 && e.speed>=0 && e.speed<=30 &&
              mag(e.dx)<=1.01f && mag(e.dy)<=1.01f)) return false;
        if (used < config.slots) { events[used++]=e; return true; }
        int count[4]={};
        for (int i=0; i<used; ++i) ++count[events[i].kind];
        const int reserve = protect ? (config.slots>=12 ? 2 : 1) : 0;
        const bool reclaim = count[e.kind]<reserve;
        int victim = -1;
        float lowest = reclaim ? 1e20f : e.strength();
        for (int i=0; i<used; ++i)
        {
            const Event& old = events[i];
            if (old.kind!=e.kind && count[old.kind]<=reserve) continue;
            if (reclaim && count[old.kind]<=reserve) continue;
            const float value = old.strength();
            if (value < lowest) { victim=i; lowest=value; }
        }
        if (victim<0) return false;
        events[victim]=e;
        return true;
    }

    void base(Vertex* v) const
    {
        for (int k=0; k<side*side; ++k) { v[k].z=0; v[k].foam=0; }
        for (int j=0; j<bands; ++j)
        {
            const Harmonic& w=waves[j];
            if (w.a==0) continue;
            float sx[MaxSide], cx[MaxSide], fade[MaxSide];
            // Separable sin(x+y). Trigonometry is linear in side length per band.
            for (int i=0; i<side; ++i)
            {
                const float spacing = .5f/invSpan[i];
                fade[i]=sat(2-4*spacing/w.length);
                if (i>=Border && i<side-Border) fade[i]=1;
                const float ax=w.kx*(centerX+axis[i])+w.phase;
                sx[i]=w.a*fade[i]*sinf(ax);
                cx[i]=w.a*fade[i]*cosf(ax);
            }
            for (int y=0; y<side; ++y)
            {
                if (fade[y]==0) continue;
                const float ay=w.ky*(centerY+axis[y]);
                const float sy=fade[y]*sinf(ay), cy=fade[y]*cosf(ay);
                Vertex* row=v+y*side;
                for (int x=0; x<side; ++x) row[x].z += sx[x]*cy + cx[x]*sy;
            }
        }
    }

    int cell(float x, bool upper) const
    {
        const float g=limit(x/config.step + float(side/2),-1,float(side));
        return int(upper ? TIDE_FLOOR(g) : -TIDE_FLOOR(-g));
    }
    Footprint bounds(int i) const
    {
        const Event& e=events[i];
        const bool boat=e.kind==Boat;
        const float r=e.size + e.age*e.speed;
        const float w=bigger(config.step*1.6f, (boat ? .65f : e.kind==Dolphin ? .72f : .45f) + e.age*.07f);
        const float reach = r+w;
        const float along = boat ? 1.4f+e.age*.18f : 0;
        const float ex = boat ? mag(e.dx)*along+mag(e.dy)*(reach+.28f*along) : reach;
        const float ey = boat ? mag(e.dy)*along+mag(e.dx)*(reach+.28f*along) : reach;
        const float x=e.x-centerX, y=e.y-centerY;
        const int lo = Border+1, hi=side-2-Border;
        const int l=cell(x-ex,false), h=cell(x+ex,true), b=cell(y-ey,false), t=cell(y+ey,true);
        Footprint f={i, l<lo?lo:l, h>hi?hi:h, b<lo?lo:b, t>hi?hi:t, 0, r,w,e.strength(),false};
        if (f.x1>=f.x0 && f.y1>=f.y0) f.cost=(f.x1-f.x0+1)*(f.y1-f.y0+1);
        return f;
    }

    void stamp(Vertex* v, const Footprint& f) const
    {
        const Event& e=events[f.slot];
        const float a=e.amplitude*sq(sat(1-e.age/e.life));
        const float invW=1/f.width, invL=1/(1.4f+e.age*.18f);
        const float outer=sq(f.radius+f.width), inner=sq(bigger(0,f.radius-f.width));
        for (int y=f.y0; y<=f.y1; ++y)
        {
            const float py=axis[y]+centerY-e.y;
            for (int x=f.x0; x<=f.x1; ++x)
            {
                const float px=axis[x]+centerX-e.x;
                float q, window=1, froth=0;
                if (e.kind==Boat)
                {
                    // Both arms live in one record. Diverge after the hull has moved on.
                    const float u=px*e.dx+py*e.dy, lateral=mag(py*e.dx-px*e.dy);
                    if (mag(u*invL)>=1) continue;
                    q=(lateral - f.radius+.28f*u)*invW;
                    window=sq(1-sq(u*invL));
                    froth=4*sat(1-lateral*1.7f)*sat(1-e.age*1.2f);
                }
                else
                {
                    const float d2=px*px+py*py;
                    if (d2>outer || d2<inner) continue;
                    q=(TIDE_SQRT(d2)-f.radius)*invW;
                }
                const float q2=smaller(1,q*q);
                const float crest=sq(1-q2);
                // Signed trough alongside the crest, C1 falloff at the support boundary.
                const float shape=crest*(1-5*q2);
                const float gain=a*window*edge[x]*edge[y];
                Vertex& out=v[y*side+x];
                out.z += shape*gain;
                const float bubbles=e.kind==Crate ? 1.2f : e.kind==Swimmer ? 8 : 6;
                out.foam += mag(gain)*(bubbles*crest+froth);
            }
        }
    }
    void compose(Vertex* v)
    {
        base(v);
        stats=Stats{};
        Footprint jobs[MaxEvents];
        int n=0;
        for (int i=0; i<used; ++i)
        {
            Footprint f=bounds(i);
            if (f.cost==0) continue;
            ++stats.active[events[i].kind];
            int pos=n++;
            while (pos>0 && jobs[pos-1].score<f.score)
            { jobs[pos]=jobs[pos-1]; --pos; }
            jobs[pos]=f;
        }
        // Reserve one complete visible footprint per class when it fits, then borrow.
        for (int pass=protect ? 0 : 1; pass<=1; ++pass)
            for (int i=0; i<n; ++i)
            {
                Footprint& f=jobs[i];
                const Kind k=events[f.slot].kind;
                if (f.chosen || (pass==0 && stats.drawn[k]) || stats.visits+f.cost>config.visits) continue;
                f.chosen=true;
                ++stats.drawn[k];
                stats.visits+=f.cost;
                stamp(v,f);
                --stats.skipped;
            }
        stats.skipped+=n;
        for (int y=0; y<side; ++y)
            for (int x=0; x<side; ++x)
            {
                Vertex& out=v[y*side+x];
                const float dx=(v[y*side+(x>0?x-1:x)].z-v[y*side+(x+1<side?x+1:x)].z)*invSpan[x];
                const float dy=(v[(y>0?y-1:y)*side+x].z-v[(y+1<side?y+1:y)*side+x].z)*invSpan[y];
                const float nz=1/TIDE_SQRT(1+dx*dx+dy*dy);
                out.nx=dx*nz; out.ny=dy*nz; out.nz=nz;
                out.foam=sat(out.foam);
            }
    }
    // Same diagonal as both renderers. Reject anything outside the interactive square.
    bool sample(const Vertex* v, float x, float y, float& h) const
    {
        if (!v || !side || !(mag(x-centerX)<=extent && mag(y-centerY)<=extent)) return false;
        const float i=(x-centerX)/config.step+side/2, j=(y-centerY)/config.step+side/2;
        const int ix=int(i), iy=int(j);
        const float s=i-ix, t=j-iy;
        const Vertex* p=v+ix+iy*side;
        if (s+t<=1) h=(1-s-t)*p[0].z+s*p[1].z+t*p[side].z;
        else h=(s+t-1)*p[side+1].z+(1-t)*p[1].z+(1-s)*p[side].z;
        return true;
    }
};

struct Tracker
{
    bool ready=false, above=false;
    float px=0, py=0, depth=0, cooldown=0, distance=0, hand=1;
    Kind previous=Boat;

    // z is the object's waterline reference, not necessarily the root/pivot.
    void observe(Ocean& o, Kind k, float x, float y, float z, float dt,
                 float gain=1, float width=1, bool autoStroke=true)
    {
        if (static_cast<unsigned>(k)>=4 || !(mag(x)<=1e6f && mag(y)<=1e6f && mag(z)<=1e6f && dt>=0))
        { ready=false; return; }
        const float rel=z-o.ambient(x,y), u=x-px, v=y-py;
        const float ds=TIDE_SQRT(u*u+v*v);
        if (!ready || k!=previous || dt<=0 || dt>.3f || ds>bigger(2,dt*45) || mag(rel-depth)>bigger(2,dt*30))
        {
            ready=true; previous=k; px=x; py=y; depth=rel; above=rel>0;
            cooldown=distance=0; hand=1;
            return;
        }
        width=limit(width,.5f,2);
        gain=limit(gain,0,3);
        const float speed=ds/dt, vertical=(rel-depth)/dt;
        const float dx=ds>.0001f ? u/ds : 1, dy=ds>.0001f ? v/ds : 0;
        cooldown-=dt;
        if (k==Dolphin)
        {
            if ((above && rel<-.055f) || (!above && rel>.055f))
            {
                const bool entry=above;
                above=!above;
                const float t=sat(-depth/(rel-depth));
                if (cooldown<=0)
                {
                    const float power=limit(mag(vertical)*.16f,.18f,1.35f)*gain;
                    o.emit({k,px+t*u,py+t*v,dx,dy,(entry ? .34f : -.17f)*power,
                            (1-t)*dt,entry?2.35f:1.65f,entry?2.15f:1.7f,.15f*width});
                    cooldown=.12f;
                }
            }
        }
        else if (mag(rel)>.65f*width || mag(depth)>.65f*width)
        { distance=0; cooldown=0; }
        else if (k==Boat && speed>.35f)
        {
            const float stride=.88f*width;
            if (distance>=stride) distance=0;
            float next=stride-distance;
            if (ds-next>=8*stride) next+=(TIDE_FLOOR((ds-next)/stride)-7)*stride;
            // Integrate by distance, including subframe source times on fast passes.
            for (int j=0; next<=ds && j<8; ++j, next+=stride)
            {
                const float t=next/ds;
                o.emit({k,px+dx*(next-1.22f*width),py+dy*(next-1.22f*width),dx,dy,
                        .105f*sat(speed/5)*gain,(1-t)*dt,3.25f,limit(.28f*speed,.6f,2.6f),.54f*width});
            }
            distance=ds+stride-next;
            if (distance>=stride || distance<0) distance=0;
        }
        else if (k==Crate && cooldown<=0)
        {
            const float force=.58f*mag(vertical)+.32f*speed;
            if (force>.04f)
            {
                o.emit({k,x,y,dx,dy,(vertical>0 ? -.07f : .07f)*gain*sat(force*2.2f),0,1.55f,1,.55f*width});
                cooldown=.32f;
            }
        }
        else if (k==Swimmer && autoStroke && speed>.12f && cooldown<=0)
        {
            o.emit({k,x+(.65f*dx-hand*.4f*dy)*width,y+(.65f*dy+hand*.4f*dx)*width,
                    dx,dy,.085f*gain*sat(.35f+speed*.45f),0,1.22f,1.3f,.1f*width});
            hand=-hand;
            cooldown=limit(.64f-.15f*speed,.24f,.64f);
        }
        px=x; py=y; depth=rel;
    }
};
}
#undef TIDE_SQRT
#undef TIDE_FLOOR
