(function () {
const $=id=>document.getElementById(id);
try {
  const kernel = new WebAssembly.Module(Uint8Array.from(atob("__WASM__"), c=>c.charCodeAt(0)));
  const w = new WebAssembly.Instance(kernel,{env:{sinf:Math.sin,cosf:Math.cos}}).exports;
  w.__wasm_call_ctors();
  const canvas=$("water"), gl=canvas.getContext("webgl",{alpha:false,antialias:true,preserveDrawingBuffer:true});
  if (!gl) throw Error("请在支持 WebGL 的浏览器中启用图形加速后打开。");
  const {sin,cos,abs,PI,sqrt,atan2,hypot}=Math, TAU=2*PI;
  const vecSub=(a,b)=>a.map((x,i)=>x-b[i]);
  const cross=([x,y,z],[u,v,t])=>[y*t-z*v,z*u-x*t,x*v-y*u];
  const unit=a=>a.map(x=>x/hypot(...a));
  const sat=x=>Math.max(0,Math.min(x,1));
  const controls=[...$("sources").querySelectorAll("input")];
  const description=[
    "切换静水可单看交互波。取消勾选会停止发波，已有波纹会自然消散。",
    "沿航迹成对发出向外展开的波瓣。转弯后，旧尾迹仍留在原来的水面。",
    "出水和入水分开触发。落水时的波环更强，扩散得更远。",
    "木箱轻微漂移并上下浮动。相对水线变化越快，箱沿的波纹越强。",
    "左右手交替在身体两侧激起短波，波纹随每次划水向外扩散。"];
  function buttons(id,selected,choose) {
    const buttons=[...$(id).children];
    const mark=k=>buttons.forEach((b,i)=>b.setAttribute("aria-pressed",String(i===k)));
    buttons.forEach((b,i)=>b.onclick=()=>{mark(i);choose(i)});
    mark(selected);
    return mark;
  }
  function shader(type,src) {
    const sh=gl.createShader(type);gl.shaderSource(sh,src);gl.compileShader(sh);
    if(!gl.getShaderParameter(sh,gl.COMPILE_STATUS)) throw Error(gl.getShaderInfoLog(sh));
    return sh;
  }
  const camera=`
    uniform vec3 eye, right, up, front;
    uniform vec2 scale;
    vec4 project(vec3 p){
      vec3 d=p-eye;
      float z=dot(d,front);
      return vec4(dot(d,right)*scale.x,dot(d,up)*scale.y,z*1.0001-.12,z);
    }`;
  function program(v,f) {
    const p=gl.createProgram();
    gl.attachShader(p,shader(gl.VERTEX_SHADER,"precision highp float;"+camera+v));
    gl.attachShader(p,shader(gl.FRAGMENT_SHADER,"precision highp float;"+f));
    gl.linkProgram(p);
    if(!gl.getProgramParameter(p,gl.LINK_STATUS)) throw Error(gl.getProgramInfoLog(p));
    return p;
  }
  const sea=program(`
    attribute vec2 coord;
    attribute float height, foam, local;
    attribute vec3 normal;
    varying vec3 pos, norm;
    varying float bubbles, deltaH;
    void main(){
      pos=vec3(coord,height); norm=normal; bubbles=foam;deltaH=local;
      gl_Position=project(pos);
    }`,`
    varying vec3 pos,norm;
    varying float bubbles, deltaH;
    uniform vec3 eye;
    uniform vec4 centers[4];
    uniform float clock, wind, difference;
    float noise(vec2 p){
      vec3 p3=fract(vec3(p.xyx)*.1031);
      p3+=dot(p3,p3.yzx+33.33);
      return fract((p3.x+p3.y)*p3.z);
    }
    float smoothNoise(vec2 p){
      vec2 i=floor(p), f=fract(p);
      f=f*f*(3.-2.*f);
      return mix(mix(noise(i),noise(i+vec2(1,0)),f.x),
        mix(noise(i+vec2(0,1)),noise(i+vec2(1,1)),f.x),f.y);
    }
    void main(){
      vec3 view=normalize(eye-pos);
      vec2 p=pos.xy;
      float t=clock;
      vec2 q=vec2(p.x*.82+p.y*.57,p.y*.82-p.x*.57);
      float a=smoothNoise(q*vec2(2.,6.)+vec2(.43,-.67)*t);
      float b=smoothNoise(p*vec2(7.,3.)+vec2(-.88,.16)*t);
      float c=smoothNoise(q*vec2(13.,24.)+vec2(.15,.32)*t);
      vec3 n=normalize(norm+vec3((vec2(a,b)-.5)*.136+(c-.5)*.055,0.)*wind);
      vec3 light=normalize(vec3(-.32,.72,.85));
      float fres=pow(1.-clamp(dot(n,view),0.,1.),3.);
      vec3 refl=reflect(-view,n);
      float level=clamp(.53+pos.z*1.06+.35*n.y+wind*.16*(a-.5),0.,1.);
      float sun=clamp(dot(refl,light),0.,1.);
      float diffuse=dot(n,light);
      vec3 deep=vec3(.016,.19,.315);
      vec3 bright=vec3(.025,.59,.65);
      vec3 color=mix(deep,bright,level)*(.7+.46*diffuse);
      color=mix(color,vec3(.68,.895,.98),clamp(.07+fres*1.2+max(.0,.84-refl.z)*.29,0.,1.));
      color+=vec3(.48,.54,.51)*pow(sun,16.)*.31+vec3(1.,.98,.84)*pow(sun,220.)*.49;
      float shadow=0.;
      for(int i=0;i<4;i++){
        vec4 obj=centers[i];
        vec2 d=p-obj.xy+vec2(-.15,.23);
        vec2 uv=vec2(dot(d,obj.zw),dot(d,vec2(-obj.w,obj.z)));
        vec2 size=i==0?vec2(2.5,1.06):i==1?vec2(1.3,.54):i==2?vec2(.99,.84):vec2(1.16,.5);
        float k=dot(uv/size,uv/size);
        shadow+=max(0.,1.-k)*.46;
      }
      color*=1.-min(.56,shadow);
      float foam=clamp(bubbles*(.65+.6*a+.45*b+.45*c),0.,1.);
      foam=clamp(foam+smoothstep(.42,.62,foam+.34*(c-.5))*.24,0.,1.);
      color=mix(color,vec3(.90,1.,.988),foam);
      if(difference>.5){
        vec3 ramp=deltaH>0.?vec3(1.,.64,.19):vec3(.12,.94,1.);
        color=mix(vec3(.027,.155,.235)*(1.-shadow)+.05*color,ramp,sqrt(clamp(abs(deltaH)*13.,0.,1.)));
      }
      gl_FragColor=vec4(color,1.);
    }`);
  const solid=program(`
    attribute vec3 pos,normal,albedo;
    varying vec3 col;
    void main(){
      float key=dot(normal,normalize(vec3(-.45,-.38,1.)));
      float sky=.5+.5*normal.z;
      col=albedo*(.58+.28*sky+.27*max(key,0.))+vec3(.01,.044,.055)*(1.-sky);
      gl_Position=project(pos);
    }`,`varying vec3 col;void main(){gl_FragColor=vec4(col,1.);}`);
  const makeBuffer=()=>gl.createBuffer();
  const coords=makeBuffer(),surface=makeBuffer(),indices=makeBuffer(),objects=makeBuffer(),localHeight=makeBuffer();
  function upload(buf,data,usage=gl.STATIC_DRAW,target=gl.ARRAY_BUFFER) {
    gl.bindBuffer(target,buf); gl.bufferData(target,data,usage);
  }
  function attr(prg,key,buf,n,stride,offset) {
    const a=gl.getAttribLocation(prg,key);
    gl.bindBuffer(gl.ARRAY_BUFFER,buf);gl.enableVertexAttribArray(a);
    gl.vertexAttribPointer(a,n,gl.FLOAT,false,stride*4,offset*4);
  }
  let n,dt,mesh,indexCount,clock=0,tier=1,paused=false,view=0;
  let zoom=1,yaw=-.12,pitch=.96,drag=null,dist=20,fx=0,fy=0,fz=0;
  const actors=[{},{},{},{}];
  const shadow=new Float32Array(16);
  const cache=[null,null,null,null];
  const batch=new Float32Array(90000);
  function geometry(k,phase) {
    if(cache[k])return cache[k];
    const arr=[];
    tideModel(k,phase,(a,b,c,hex)=>{
      const rgb=[1,3,5].map(i=>parseInt(hex.slice(i,i+2),16)/255);
      const N=unit(cross(vecSub(b,a),vecSub(c,a)));
      for(const P of [a,b,c]) arr.push(...P,...N,...rgb);
    });
    if(k===0||k===2)cache[k]=arr;
    return arr;
  }
  function addModel(k,A) {
    const local=geometry(k,A.phase), cy=cos(A.yaw),sy=sin(A.yaw),cp=cos(A.pitch),sp=sin(A.pitch);
    const cr=cos(A.roll),sr=sin(A.roll);
    const vx=[cy*cp,sy*cp,sp], vy=[-sy*cr-cy*sp*sr,cy*cr-sy*sp*sr,cp*sr], vz=cross(vx,vy);
    for(let i=0;i<local.length;i+=9) {
      for(let j=0;j<3;j++){
        batch[ptr+j]=A.xyz[j]+local[i]*vx[j]+local[i+1]*vy[j]+local[i+2]*vz[j];
        batch[ptr+3+j]=local[i+3]*vx[j]+local[i+4]*vy[j]+local[i+5]*vz[j];
        batch[ptr+6+j]=local[i+6+j];
      }
      ptr+=9;
    }
    shadow.set([A.x,A.y,cy,sy],k*4);
  }
  let ptr=0;
  function parameters(){
    $("ampValue").textContent=$("amp").value+" cm";
    $("lengthValue").textContent=Number($("length").value).toFixed(1)+" m";
    $("angleValue").textContent=$("angle").value+"°";
  }
  function move(h) {
    clock+=h;
    const t=clock;
    w.tickSea(h,+$("amp").value/16,+$("length").value/12,+$("angle").value-17,1);
    function place(i,x,y,z,dx,dy,phase,gain) {
      Object.assign(actors[i],{x,y,z,yaw:atan2(dy,dx),phase});
      w.source(i,x,y,z,h,controls[i].checked?gain:-1);
    }
    const k=t*1.04;
    place(0,-3.1+3.86*sin(k),1.28+2.56*cos(k),.01,3.86*cos(k),-2.56*sin(k),0,1.18);
    const a=TAU*t/4.75, leap=cos(a);
    const z=Math.max(-1.02,1.45-2.74*(1-leap));
    place(1,4.15+3.18*sin(a),1.38+.52*sin(a),z,cos(a)*3.18,cos(a)*.52,8*t,1.42);
    const bx=-4.38+.25*sin(1.25*t),by=-3.06+.28*cos(t);
    place(2,bx,by,.12*sin(3.4*t)-.09*sin(2.1*t),1,.35+.24*sin(t),0,1.35);
    const j=t*.425;
    place(3,2.94+3.13*sin(j),-3.38+.94*cos(j),.02,3.13*cos(j),-.94*sin(j),t*TAU/1.0,1.13);
    w.renderSea();
    for(let i=0;i<4;i++){
      const A=actors[i], {x,y}=A, dx=cos(A.yaw),dy=sin(A.yaw);
      const height=(u,v)=>w.heightAt(x+u*dx-v*dy,y+u*dy+v*dx);
      const d=i===0?1.4:i===2?.48:.59;
      let tilt=atan2(height(d,0)-height(-d,0),2*d);
      A.roll=.78*atan2(height(0,d*.55)-height(0,-d*.55),1.1*d);
      let base=(height(d,0)+height(-d,0)+2*height(0,0))*.25;
      if(i===0){A.roll-=.08;tilt+=.035}
      if(i===1){tilt=atan2(-2.74*sin(a),Math.max(.35,3.18*abs(cos(a))));base=w.baseAt(x,y);A.roll=0}
      if(i===2){A.roll+=.105*sin(3*t);tilt+=.08*cos(t*2.7);base=w.baseAt(x,y)}
      A.pitch=tilt;
      A.xyz=[x,y,base+A.z];
    }
    upload(surface,mesh,gl.DYNAMIC_DRAW);
    if($("delta").checked) upload(localHeight,new Float32Array(w.memory.buffer,w.residual(),n*n),gl.DYNAMIC_DRAW);
    ptr=0;actors.forEach((a,k)=>addModel(k,a));
    upload(objects,batch.subarray(0,ptr),gl.DYNAMIC_DRAW);
    $("slots").textContent=w.metric(2)+" / "+w.metric(3);
    $("cost").textContent=w.metric(4).toLocaleString()+" / "+w.metric(5).toLocaleString();
    $("fill").style.width=(100*w.metric(4)/w.metric(5))+"%";
  }
  function setup(level) {
    tier=level; w.resetSea(level); n=w.metric(0);dt=1/w.metric(1);
    mesh=new Float32Array(w.memory.buffer,w.vertices(),n*n*5);
    const axis=new Float32Array(w.memory.buffer,w.coordinates(),n);
    const xy=[],idx=[];
    for(let y=0;y<n;y++) for(let x=0;x<n;x++){
      xy.push(axis[x],axis[y]);
      const i=y*n+x;
      if(x<n-1&&y<n-1)idx.push(i,i+1,i+n,i+1,i+n+1,i+n);
    }
    upload(coords,new Float32Array(xy));
    upload(localHeight,new Float32Array(n*n));
    indexCount=idx.length; upload(indices,new Uint16Array(idx),gl.STATIC_DRAW,gl.ELEMENT_ARRAY_BUFFER);
    $("grid").textContent=n+" × "+n+"  ·  "+w.metric(1)+" Hz";
    const start=clock;
    clock-=Math.round(3/dt)*dt;
    for(let i=0;i<Math.round(3/dt);i++)move(dt);
    clock=start;
  }
  function draw(elapsed) {
    const dpr=Math.min(2,window.devicePixelRatio||1);
    const W=Math.round(canvas.clientWidth*dpr),H=Math.round(canvas.clientHeight*dpr);
    if(W!==canvas.width||H!==canvas.height){canvas.width=W;canvas.height=H}
    const aspect=W/H, factor=1-Math.exp(-elapsed*7), focus=view?actors[view-1]:null;
    fx+=((focus?focus.x:0)-fx)*factor;fy+=((focus?focus.y:0)-fy)*factor;
    fz+=((focus?Math.max(0,focus.xyz[2])*.48:0)-fz)*factor;
    dist+=(([16.9,8.8,7.2,5.25,4.55][view]*Math.max(1,1.37/aspect)*zoom)-dist)*factor;
    const right=[cos(yaw),sin(yaw),0],front=[-sin(yaw)*cos(pitch),cos(yaw)*cos(pitch),-sin(pitch)],up=cross(right,front);
    const eye=[fx,fy,fz].map((v,i)=>v-front[i]*dist);
    function bind(p){
      gl.useProgram(p);
      for(const [name,v] of Object.entries({eye,right,front,up}))gl.uniform3fv(gl.getUniformLocation(p,name),v);
      gl.uniform2f(gl.getUniformLocation(p,"scale"),2.48/aspect,2.48);
    }
    gl.viewport(0,0,W,H);gl.clearColor(.27,.59,.69,1);
    gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);gl.enable(gl.DEPTH_TEST);
    bind(sea);
    gl.uniform1f(gl.getUniformLocation(sea,"clock"),clock);
    gl.uniform1f(gl.getUniformLocation(sea,"wind"),sat($("amp").value/12));
    gl.uniform1f(gl.getUniformLocation(sea,"difference"),$("delta").checked?1:0);
    gl.uniform4fv(gl.getUniformLocation(sea,"centers[0]"),shadow);
    attr(sea,"coord",coords,2,2,0);attr(sea,"height",surface,1,5,0);
    attr(sea,"local",localHeight,1,1,0);
    attr(sea,"normal",surface,3,5,1);attr(sea,"foam",surface,1,5,4);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER,indices);gl.drawElements(gl.TRIANGLES,indexCount,gl.UNSIGNED_SHORT,0);
    bind(solid);
    attr(solid,"pos",objects,3,9,0);attr(solid,"normal",objects,3,9,3);attr(solid,"albedo",objects,3,9,6);
    gl.drawArrays(gl.TRIANGLES,0,ptr/9);
  }
  const presets=[[0,12,17],[12,12,17],[40,21,-26],[54,9,68]];
  const preset=buttons("presets",1,i=>{
    ["amp","length","angle"].forEach((key,k)=>$(key).value=presets[i][k]);
    parameters();if(paused)move(0);
  });
  for(const id of ["amp","length","angle"])$(id).oninput=()=>{preset(-1);parameters();if(paused)move(0)};
  buttons("tiers",1,setup);
  const updateText=()=>{$("text").textContent=$("delta").checked?"相对基础浪，橙色表示水面抬升，青色表示下陷。色彩在高度差达到 7.7 cm 时饱和。":description[view]};
  $("delta").onchange=()=>{
    updateText();
    if($("delta").checked)upload(localHeight,new Float32Array(w.memory.buffer,w.residual(),n*n),gl.DYNAMIC_DRAW);
  };
  buttons("views",0,i=>{view=i;zoom=1;updateText()});
  $("text").textContent=description[0];
  $("pause").onclick=()=>{paused=!paused;$("pause").textContent=paused?"▷　继续":"Ⅱ　暂停"};
  canvas.onpointerdown=e=>{canvas.setPointerCapture(e.pointerId);drag=[e.clientX,e.clientY]};
  canvas.onpointermove=e=>{
    if(!drag)return;
    yaw-=(e.clientX-drag[0])*.006;pitch=Math.max(.46,Math.min(1.53,pitch+(e.clientY-drag[1])*.005));
    drag=[e.clientX,e.clientY];
  };
  canvas.onpointerup=canvas.onpointercancel=()=>drag=null;
  canvas.addEventListener("wheel",e=>{e.preventDefault();zoom=Math.min(1.8,Math.max(.55,zoom*Math.exp(.001*e.deltaY)))},{passive:false});
  parameters();setup(tier);draw(2);
  let last=performance.now(), debt=0;
  function frame(now) {
    const elapsed=Math.max(0,Math.min(.1,(now-last)*.001));last=now;
    if(!paused){debt+=elapsed;while(debt>=dt){debt-=dt;move(dt)}}
    draw(elapsed);
    requestAnimationFrame(frame);
  }
  requestAnimationFrame(frame);
} catch(e) {
  $("error").hidden=false;$("error").textContent="演示初始化失败。"+e.message;
  console.error(e);
}
})();
