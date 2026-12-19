// Independent GLES 3.0 measurement harness. All entry points run on the GLSurfaceView thread.
#include <jni.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <time.h>
#include <stdint.h>
#include "../TideLite/Source/TideLite/Public/TideKernel.h"
#include "../TideLite/Source/TideLite/Private/TideDemoData.inl"

namespace {
using namespace tide;
constexpr int MaxVertices = MaxSide*MaxSide;
constexpr float Gains[] = {1.18f,1.42f,1.35f,1.13f};
struct Vec {
    float x,y,z;
    Vec operator-(Vec b) const { return {x-b.x,y-b.y,z-b.z}; }
    Vec cross(Vec b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
    float dot(Vec b) const { return x*b.x+y*b.y+z*b.z; }
    Vec normal() const {
        float k=1.f/sqrtf(bigger(dot(*this),1e-12f));
        return {k*x,k*y,k*z};
    }
};
struct PropVertex { Vec p, color; };
struct Pose { float m[16]; };
Ocean sim;
Spectrum spectrum;
Tracker trackers[4];
Pose poses[4];
Vertex mesh[MaxVertices];
float coords[MaxVertices*2];
GLushort indices[6*(MaxSide-1)*(MaxSide-1)];
constexpr int propCount() {
    int n=0;
    for (auto model : tide_demo::Models) n+=model.count*3;
    return n;
}
PropVertex props[propCount()];
int stage, mask, focus=-1, triangles;
float aspect=1.f, accumulated, untilNext;
double playTime;
bool ready;
jint stats[12];
GLuint waterVAO, propVAO, buffers[4];
struct Program { GLuint id; GLint camera, scale, transform; } sea, objects;

const char* vertexHeader=R"GLSL(#version 300 es
precision highp float;
uniform vec3 eye;
uniform vec3 scale;
vec4 project(vec3 p) {
    vec3 r=p-eye;
    float z=dot(r,vec3(0.,-.574,-.819));
    // Near/far at 0.25 and 4 times the camera distance keep 16-bit depth useful.
    return vec4(r.x*scale.x,dot(r,vec3(0.,-.819,.574))*scale.y,
                z*(17./15.)-scale.z*(8./15.),z);
}
)GLSL";
const char* waveVS=R"GLSL(
layout(location=0) in vec2 xy;
layout(location=1) in vec4 zn;
layout(location=2) in float foam;
out mediump vec3 n;
out mediump vec3 viewDir;
out mediump vec2 masks;
void main() {
    vec3 p=vec3(xy,zn.x);
    gl_Position=project(p);
    n=zn.yzw;
    viewDir=normalize(eye-p);
    masks=vec2(clamp(.5+.88*zn.x,0.,1.),foam);
}
)GLSL";
const char* waveFS=R"GLSL(#version 300 es
precision mediump float;
in vec3 n;
in vec3 viewDir;
in vec2 masks;
out vec4 color;
void main() {
    vec3 N=normalize(n), V=normalize(viewDir);
    float rim=1.-clamp(dot(N,V),0.,1.);
    // Directional slope contrast keeps centimetre-scale ripples visible in LDR.
    float shade=clamp(masks.x+dot(N.xy,vec2(-1.85,-1.32)),0.,1.);
    vec3 base=mix(vec3(.004,.035,.085),vec3(.013,.255,.284),shade);
    vec3 water=mix(base,vec3(.25,.55,.73),rim*rim);
    float glint=clamp((dot(reflect(-V,N),normalize(vec3(.78,.21,.59)))-.92)*12.5,0.,1.);
    glint*=glint;
    water+=vec3(.83,.77,.62)*glint*glint;
    color=vec4(sqrt(mix(water,vec3(.75,.91,.94),masks.y)),1.);
}
)GLSL";
const char* propVS=R"GLSL(
layout(location=0) in vec3 position;
layout(location=1) in vec3 rgb;
uniform mat4 transform;
out mediump vec3 tint;
void main() {
    gl_Position=project((transform*vec4(position,1.)).xyz);
    tint=rgb;
}
)GLSL";
const char* propFS=R"GLSL(#version 300 es
precision mediump float;
in vec3 tint;
out vec4 color;
void main() { color=vec4(tint,1.); }
)GLSL";

GLuint compile(GLenum type,const char* body) {
    GLuint shader=glCreateShader(type);
    const char* src[]={type==GL_VERTEX_SHADER ? vertexHeader : "",body};
    glShaderSource(shader,2,src,nullptr);
    glCompileShader(shader);
    GLint ok=0; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(ok) return shader;
    char err[1024]={};
    glGetShaderInfoLog(shader,sizeof(err),nullptr,err);
    __android_log_print(ANDROID_LOG_ERROR,"TideLite","Shader: %s",err);
    glDeleteShader(shader); return 0;
}
bool linkProgram(Program& p,const char* vs,const char* fs) {
    GLuint v=compile(GL_VERTEX_SHADER,vs), f=compile(GL_FRAGMENT_SHADER,fs);
    if(!v || !f) { glDeleteShader(v); glDeleteShader(f); return false; }
    p.id=glCreateProgram();
    glAttachShader(p.id,v); glAttachShader(p.id,f);
    glLinkProgram(p.id);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok=0; glGetProgramiv(p.id,GL_LINK_STATUS,&ok);
    if(!ok) {
        char err[1024]={};
        glGetProgramInfoLog(p.id,sizeof(err),nullptr,err);
        __android_log_print(ANDROID_LOG_ERROR,"TideLite","Link: %s",err);
        glDeleteProgram(p.id); return false;
    }
    p.camera=glGetUniformLocation(p.id,"eye");
    p.scale=glGetUniformLocation(p.id,"scale");
    p.transform=glGetUniformLocation(p.id,"transform");
    return true;
}
void attribute(GLuint loc,int size,int stride,int offset) {
    glEnableVertexAttribArray(loc);
    glVertexAttribPointer(loc,size,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(uintptr_t(offset)));
}
void createModels() {
    int k=0;
    Vec light=Vec{-.45f,.38f,1.f}.normal();
    for (auto model : tide_demo::Models) {
        auto point=[&](int index) {
            auto p=model.points[index];
            return Vec{p.x*.001f,-p.y*.001f,p.z*.001f};
        };
        for (int i=0;i<model.count;i++) {
            auto face=model.faces[i];
            Vec a=point(face.a),b=point(face.b),c=point(face.c);
            Vec n=(c-a).cross(b-a).normal();
            float shade=sqrtf(.49f+.15f*n.z+.42f*bigger(0,n.dot(light)))/255.f;
            Vec col={face.r*shade,face.g*shade,face.b8*shade};
            props[k++]={a,col}; props[k++]={b,col}; props[k++]={c,col};
        }
    }
    glBindVertexArray(propVAO);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[3]);
    glBufferData(GL_ARRAY_BUFFER,sizeof(props),props,GL_STATIC_DRAW);
    attribute(0,3,sizeof(PropVertex),0); attribute(1,3,sizeof(PropVertex),sizeof(Vec));
}
void createGrid() {
    int n=sim.side,count=0;
    for(int y=0;y<n;y++) for(int x=0;x<n;x++) {
        int i=y*n+x;
        coords[2*i]=sim.axis[x]; coords[2*i+1]=sim.axis[y];
        if(x==n-1 || y==n-1) continue;
        indices[count++]=i; indices[count++]=i+n; indices[count++]=i+1;
        indices[count++]=i+1; indices[count++]=i+n; indices[count++]=i+n+1;
    }
    triangles=count;
    glBindVertexArray(waterVAO);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[0]);
    glBufferData(GL_ARRAY_BUFFER,2*n*n*sizeof(float),coords,GL_STATIC_DRAW);
    attribute(0,2,2*sizeof(float),0);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[1]);
    glBufferData(GL_ARRAY_BUFFER,n*n*sizeof(Vertex),nullptr,GL_DYNAMIC_DRAW);
    attribute(1,4,sizeof(Vertex),0); attribute(2,1,sizeof(Vertex),4*sizeof(float));
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,buffers[2]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,count*sizeof(GLushort),indices,GL_STATIC_DRAW);
}
void pose(int i,float x,float y,float z,float dx,float dy,float pitch,float roll,float dt) {
    y=-y; z+=sim.ambient(x,y);
    float yaw=atan2f(-dy,dx),cy=cosf(yaw),sy=sinf(yaw);
    float cp=cosf(pitch),sp=sinf(pitch),cr=cosf(roll),sr=sinf(roll);
    poses[i]={{cp*cy,cp*sy,sp,0,
                sr*sp*cy-cr*sy,sr*sp*sy+cr*cy,-sr*cp,0,
                -cr*sp*cy-sr*sy,-cr*sp*sy+sr*cy,cr*cp,0,
                x,y,z,1}};
    if(stage>=2 && (mask&(1<<i))) trackers[i].observe(sim,Kind(i),x,y,z,dt,Gains[i]);
}
void update(float dt) {
    playTime+=dt;
    float t=float(playTime),k=t*1.04f,a=Tau*t/4.75f,j=t*.425f,leap=cosf(a);
    sim.advance(spectrum,dt);
    pose(0,-3.1f+3.86f*sinf(k),1.28f+2.56f*cosf(k),.01f,
         3.86f*cosf(k),-2.56f*sinf(k),.035f,-.08f,dt);
    pose(1,4.15f+3.18f*sinf(a),1.38f+.52f*sinf(a),bigger(-1.02f,1.45f-2.74f*(1-leap)),
         3.18f*leap,.52f*leap,atan2f(-2.74f*sinf(a),bigger(.35f,3.18f*mag(leap))),0,dt);
    pose(2,-4.38f+.25f*sinf(1.25f*t),-3.06f+.28f*cosf(t),
         .12f*sinf(3.4f*t)-.09f*sinf(2.1f*t),1,.35f+.24f*sinf(t),
         .08f*cosf(t*2.7f),.105f*sinf(3*t),dt);
    pose(3,2.94f+3.13f*sinf(j),-3.38f+.94f*cosf(j),.02f,
         3.13f*cosf(j),-.94f*sinf(j),0,.14f*sinf(Tau*t),dt);
    if(stage==0) return;
    sim.compose(mesh);
    int n=sim.side*sim.side;
    glBindBuffer(GL_ARRAY_BUFFER,buffers[1]);
    glBufferSubData(GL_ARRAY_BUFFER,0,n*sizeof(Vertex),mesh);
    stats[1]=sim.stats.visits; stats[2]=sim.stats.skipped;
    for(int i=0;i<4;i++) stats[3+i]=sim.stats.drawn[i];
    float lo=0,hi=0;
    for(int i=0;i<n;i++) { hi=bigger(hi,mesh[i].z); lo=smaller(lo,mesh[i].z); }
    stats[10]=lroundf(1000*hi); stats[11]=lroundf(1000*lo);
}
void resetState(int mode,int bits,float height) {
    stage=mode; mask=bits&15; focus=-1;
    for (int i=0;i<4;i++) {
        trackers[i]=Tracker{};
        if(mask==(1<<i)) focus=i;
    }
    // Bit 4 mutes feedback after choosing the subject. Camera, tier and poses stay identical.
    if(bits&16) mask=0;
    sim.init(quality(stage-2));
    spectrum=Spectrum{}; spectrum.scale=height;
    playTime=-.9; accumulated=0; untilNext=1.f/sim.config.hz;
    for(auto& value : stats) value=0;
    stats[7]=stage?sim.side:0; stats[8]=stage?sim.config.visits:0; stats[9]=int(sim.config.hz);
    if(stage) createGrid();
    update(0);
}
void bind(const Program& p) {
    constexpr float distances[]={9.4f,10.f,5.8f,5.7f};
    float d=(focus<0?19.8f:distances[focus])*bigger(1.f,1.45f/aspect);
    float x=0,y=0,z=0;
    if(focus>=0) {
        const float* m=poses[focus].m;
        x=m[12]; y=m[13]; z=bigger(0,m[14])*.4f;
    }
    glUseProgram(p.id);
    glUniform3f(p.camera,x,y+.574f*d,z+.819f*d);
    glUniform3f(p.scale,2.62f/aspect,2.62f,d);
}
void render() {
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    bind(objects); glBindVertexArray(propVAO);
    int first=0;
    for(int i=0;i<4;i++) {
        int count=3*tide_demo::Models[i].count;
        if(focus<0 || i==focus) {
            glUniformMatrix4fv(objects.transform,1,GL_FALSE,poses[i].m);
            glDrawArrays(GL_TRIANGLES,first,count);
        }
        first+=count;
    }
    if(stage) {
        bind(sea); glBindVertexArray(waterVAO);
        glDrawElements(GL_TRIANGLES,triangles,GL_UNSIGNED_SHORT,nullptr);
    }
}
int64_t ns() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC,&t);
    return int64_t(t.tv_sec)*1000000000LL+t.tv_nsec;
}
} // namespace

extern "C" JNIEXPORT jboolean JNICALL
Java_org_tidelite_probe_MainActivity_init(JNIEnv*,jclass) {
    ready=false;
    if(!linkProgram(sea,waveVS,waveFS) || !linkProgram(objects,propVS,propFS)) return JNI_FALSE;
    glGenVertexArrays(1,&waterVAO); glGenVertexArrays(1,&propVAO);
    glGenBuffers(4,buffers);
    createModels();
    glDisable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST);
    glClearColor(.07f,.15f,.2f,1);
    resetState(2,15,.75f);
    ready=glGetError()==GL_NO_ERROR;
    return ready ? JNI_TRUE : JNI_FALSE;
}
extern "C" JNIEXPORT void JNICALL
Java_org_tidelite_probe_MainActivity_resize(JNIEnv*,jclass,jint width,jint height) {
    if(width<=0 || height<=0) return;
    aspect=float(width)/height;
    glViewport(0,0,width,height);
}
extern "C" JNIEXPORT void JNICALL
Java_org_tidelite_probe_MainActivity_reset(JNIEnv*,jclass,jint mode,jint bits,jfloat height) {
    if(ready) resetState(mode,bits,height);
}
extern "C" JNIEXPORT void JNICALL
Java_org_tidelite_probe_MainActivity_frame(JNIEnv* env,jclass,jfloat dt,jintArray out) {
    if(!ready) return;
    stats[0]=-1;
    dt=bigger(dt,0); accumulated+=dt; untilNext-=dt;
    if(untilNext<=.0001f) {
        int64_t start=ns();
        update(accumulated);
        stats[0]=int((ns()-start+500)/1000);
        accumulated=0;
        float interval=1.f/sim.config.hz;
        untilNext+=interval;
        if(untilNext<=0) untilNext=interval;
    }
    render();
    if(out && env->GetArrayLength(out)>=12) env->SetIntArrayRegion(out,0,12,stats);
}
