// Run without a server, browser or compiler: node Tests/Preview.js
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const file = fs.readFileSync(path.join(__dirname,"..","TideLite-Demo.html"),"utf8");
const raw = file.match(/atob\("([a-zA-Z0-9+/=]+)"\)/);
assert(raw);
const kernel = new WebAssembly.Module(Buffer.from(raw[1],"base64"));
const w = new WebAssembly.Instance(kernel,{env:{sinf:Math.sin,cosf:Math.cos}}).exports;
w.__wasm_call_ctors();
for (const tier of [0,1,2]) {
    w.resetSea(tier);
    const n=w.metric(0), dt=1/w.metric(1);
    assert.equal(n,[81,113,145][tier]);
    const half=(n-1)/2;
    const vertices=new Float32Array(w.memory.buffer,w.vertices(),n*n*5);
    const at=(x,y)=>vertices[(x+n*y)*5];
    w.tickSea(0,0,1,0,1);
    w.renderSea();
    assert.equal(at(half,half),0);
    for (let k=0;k<4;k++) {
        w.resetSea(tier);
        let peak=0;
        for(let frame=0;frame<60;frame++) {
            w.tickSea(dt,.75,1,0,1);
            const t=frame*dt;
            w.source(k,k===0?4*t:k===3?t:0,0,k===1?Math.sin(6*t):k===2?.15*Math.sin(4*t):0,dt,1);
            w.renderSea();
            assert(w.metric(4)<=w.metric(5) && w.metric(2)<=w.metric(3));
            assert(Math.abs(w.heightAt(0,0)-at(half,half))<1e-5);
            const local=new Float32Array(w.memory.buffer,w.residual(),n*n);
            for(const h of local) peak=Math.max(peak,Math.abs(h));
        }
        assert(peak>.005,"Missing response "+k);
        w.tickSea(4,1,1,0,1);
        w.renderSea();
        assert.equal(w.metric(2),0);
        assert.equal(w.metric(4),0);
        assert(new Float32Array(w.memory.buffer,w.residual(),n*n).every(v=>v===0));
    }
    console.log("PASS tier",tier,"all four responses, expiry, height queries and budgets");
}
