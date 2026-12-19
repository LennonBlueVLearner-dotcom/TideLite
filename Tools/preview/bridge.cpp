#include "TideKernel.h"
using namespace tide;
static Ocean water;
static Vertex mesh[MaxSide*MaxSide];
static Vertex reference[MaxSide*MaxSide];
static float deviation[MaxSide*MaxSide];
static Tracker drivers[4];
static Spectrum sea;

extern "C" {
void resetSea(int tier)
{
    water.init(quality(tier));
    for (Tracker& t : drivers) t=Tracker{};
    sea=Spectrum{};
    water.advance(sea,0);
}
void tickSea(float dt,float height,float length,float heading,float speed)
{
    sea.scale=height;
    sea.stretch=length;
    sea.turn=heading;
    sea.rate=speed;
    water.advance(sea,dt);
}
void source(int k,float x,float y,float relativeZ,float dt,float amount)
{
    if (k<0 || k>=4) return;
    if (amount<0) { drivers[k].ready=false; return; }
    drivers[k].observe(water,Kind(k),x,y,relativeZ+water.ambient(x,y),dt,amount);
}
void renderSea() { water.compose(mesh); }
float* residual()
{
    water.base(reference);
    for(int i=0;i<water.side*water.side;++i) deviation[i]=mesh[i].z-reference[i].z;
    return deviation;
}
Vertex* vertices() { return mesh; }
float* coordinates() { return water.axis; }
float heightAt(float x,float y)
{
    float h=0;
    return water.sample(mesh,x,y,h)?h:water.ambient(x,y);
}
float baseAt(float x,float y) { return water.ambient(x,y); }
int metric(int k)
{
    switch (k)
    {
        case 0: return water.side;
        case 1: return int(water.config.hz);
        case 2: return water.used;
        case 3: return water.config.slots;
        case 4: return water.stats.visits;
        case 5: return water.config.visits;
        case 6: return water.stats.skipped;
        default: return 0;
    }
}
}
