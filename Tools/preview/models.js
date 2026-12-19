// Local metres, X forward, Y port, Z up. The caller applies the rigid transform.
function tideModel(type, phase, tri) {
  const {cos, sin, PI, hypot} = Math, tau = 2*PI, sides = [-1,1];
  const add = (a,b) => a.map((v,i)=>v+b[i]), mul = (a,k) => a.map(v=>v*k);
  const cross = ([x,y,z],[i,j,k]) => [y*k-z*j,z*i-x*k,x*j-y*i];
  const unit = a => mul(a,1/hypot(...a));
  const q = (a,b,c,d,col) => {tri(a,b,c,col); tri(a,c,d,col)};
  const ring = (p,u,v,n) => Array.from({length:n},(_,i)=>{
    const t = i*tau/n;
    return add(add(p,mul(u,cos(t))),mul(v,sin(t)));
  });
  const section = (x,y,z,ry,rz,n=8,roll=0) =>
    ring([x,y,z],[0,ry*cos(roll),ry*sin(roll)],[0,-rz*sin(roll),rz*cos(roll)],n);
  function cap(a,col,reverse) {
    for (let i=2;i<a.length;i++)
      if (reverse) tri(a[0],a[i],a[i-1],col);
      else tri(a[0],a[i-1],a[i],col);
  }
  function link(a,b,col) {
    for (let i=0;i<a.length;i++) {
      const j = (i+1)%a.length;
      q(a[i],a[j],b[j],b[i],typeof col==='string' ? col : col[i]);
    }
  }
  function solid(a,b,col) {
    cap(a,col,true); link(a,b,col); cap(b,col,false);
  }
  const rect = (x,y,z,w,h) => [[x,y-w,z-h],[x,y+w,z-h],[x,y+w,z+h],[x,y-w,z+h]];
  const box = (x,y,z,l,w,h,col) =>
    solid(rect(x-l/2,y,z,w/2,h/2),rect(x+l/2,y,z,w/2,h/2),col);
  // Tapered appendages and square-section beams share an orthonormal frame.
  function rod(a,b,r,col,t=r,n=4) {
    const dir = unit(add(b,mul(a,-1)));
    const u = unit(cross(Math.abs(dir[2])>.96 ? [0,1,0] : [0,0,1],dir));
    const v = cross(dir,u);
    const end = (p,k) => n===4 ?
      [[-1,-1],[1,-1],[1,1],[-1,1]].map(([i,j])=>add(add(p,mul(u,i*k)),mul(v,j*k))) :
      ring(p,mul(u,k),mul(v,k),n);
    solid(end(a,r),end(b,t),col);
  }
  if (type===0) {
    const ivory='#fff7e8', orange='#f75b19', rubber='#162b38', trim='#aac7cb';
    // Waterline, flare, sheer stripe, rub rail and inset walking deck.
    let prev;
    for (const [x,w,z] of [[-1.83,.67,.47],[-1.51,.81,.49],[.43,.825,.50],
                           [1.24,.65,.57],[1.83,.32,.66],[2.15,.028,.74]]) {
      const edge = [[0,-.39],[.72,-.17],[.94,z-.28],[1,z-.13],[1,z-.073],[.98,z],[.85,z]];
      const shape = edge.concat(edge.slice(1).reverse().map(([y,h])=>[-y,h]));
      const row = shape.map(([y,h])=>[x,y*w,h]);
      const bands = [rubber,ivory,orange,rubber,ivory,ivory];
      if (!prev) cap(row,ivory,true);
      else link(prev,row,[...bands,'#dfd9c5',...bands.reverse()]);
      prev = row;
    }
    cap(prev,ivory,false);
    box(-2.01,0,.16,.34,.42,.91,rubber);
    box(-2.01,0,.48,.38,.45,.07,orange);
    box(-1.44,0,.625,.38,1.10,.31,ivory);
    box(-1.44,0,.795,.39,1.11,.075,'#df8748');
    box(-.04,0,.63,1.81,1.20,.31,ivory);
    const pane = (z,a,b,w) => [[a,-w,z],[b,-w,z],[b,w,z],[a,w,z]];
    const low=pane(.78,-.90,.82,.576), high=pane(1.27,-.77,.405,.495);
    link(low,high,['#185165','#287588','#185165','#104156']);
    for (let i=0;i<4;i++) rod(low[i],high[i],.036,ivory);
    rod([.82,0,.78],[.405,0,1.27],.022,ivory);
    box(-.18,0,1.29,1.51,1.27,.090,ivory);
    box(-.18,0,1.356,1.47,1.23,.068,orange);
    box(-.13,0,1.40,.62,.72,.052,ivory);
    box(-.13,0,1.43,.52,.62,.033,'#20536a');
    rod([-.78,0,1.39],[-.95,0,1.91],.017,rubber);
    box(-.95,0,1.90,.063,.063,.10,ivory);
    for (const s of sides) {
      box(-.05,s*.54,1.035,.052,.113,.51,ivory);
      box(.36,s*.56,1.41,.16,.095,.065,s>0?'#ff312e':'#2bd89b');
      let last;
      for (const [x,y,z] of [[.30,.77,.49],[1.20,.61,.56],[1.80,.30,.65],[2.07,0,.72]]) {
        const top=[x,s*y,z+.25];
        if (y) rod([x,s*y,z],top,.017,trim);
        if (last) rod(last,top,.023,ivory);
        last=top;
      }
    }
  } else if (type===1) {
    const back='#456785', flank='#739bb4', blue='#94c1cb', belly='#e5f9f3';
    const palette=[flank,back,back,back,back,flank,blue,belly,belly,belly,belly,blue];
    const bend=([x,y,z])=>[x,y,z+.151*Math.max(0,-x-.08)**2*sin(phase+x*1.82)];
    let prev;
    for (const [x,w,h,z] of [[-1.09,.074,.043,.03],[-.80,.07,.100,.02],
       [-.51,.136,.158,.005],[-.11,.218,.232,0],[.24,.237,.257,.009],
       [.57,.21,.23,.015],[.753,.161,.175,.008],[.86,.114,.10,-.029],
       [.90,.081,.058,-.067],[1.112,.06,.045,-.053],[1.15,.035,.022,-.045]]) {
      const row=section(x,0,z,w,h,12).map(bend);
      if (!prev) cap(row,blue,true);
      else link(prev,row,palette);
      prev=row;
    }
    cap(prev,blue,false);
    // Each fin has a cambered leading face and a thinner trailing edge.
    function fin(edge,top,bottom,c1,c2,flip) {
      if (flip) edge.reverse();
      for (let i=0;i<edge.length;i++) {
        const a=edge[i],b=edge[(i+1)%edge.length];
        tri(top,a,b,c1); tri(bottom,b,a,c2);
      }
    }
    fin([[.17,0,.209],[-.11,0,.428],[-.31,0,.51],[-.218,0,.36],[-.274,0,.154]],
        [-.086,.060,.244],[-.086,-.060,.244],back,back,true);
    for (const s of sides) {
      fin([[-.875,0,.022],[-.977,s*.224,.031],[-1.284,s*.384,.084],
          [-1.176,s*.189,.055],[-1.10,0,.015]].map(bend),
          bend([-1.04,s*.112,.072]),bend([-1.048,s*.112,-.012]),back,blue,s<0);
      fin([[.424,s*.15,-.068],[.182,s*.382,-.17],[-.089,s*.50,-.292],
          [.031,s*.332,-.205],[.189,s*.16,-.115]],
          [.205,s*.281,-.108],[.199,s*.281,-.185],flank,blue,s<0);
      rod([.659,s*.177,-.018],[.659,s*.194,-.018],.027,'#10283c',.021,8);
      const lip=[.903,s*.076,-.081];
      rod([.805,s*.119,-.082],lip,.005,back,.004);
      rod(lip,[1.118,s*.053,-.066],.004,back,.003);
    }
  } else if (type===2) {
    const grain=['#b3662e','#c67939','#a85a25','#bc7133','#d68841'];
    const oak='#e7a454', brace='#edae5f', metal='#425360';
    box(0,0,0,.982,.982,.982,'#6f361c');
    for (const s of sides) {
      for (let i=0;i<5;i++) {
        const a=(i-2)*.186, h=s*.495, l=a-.088, r=a+.088, end=s*.46;
        q([l,h,-end],[l,h,end],[r,h,end],[r,h,-end],grain[i]);
        q([h,l,-end],[h,r,-end],[h,r,end],[h,l,end],grain[4-i]);
        q([l,-end,h],[r,-end,h],[r,end,h],[l,end,h],grain[i]);
      }
      for (const d of sides) {
        box(.5*s,.5*d,0,.131,.131,1.13,oak);
        box(.5*s,0,.5*d,.131,.87,.131,oak);
        box(0,.5*s,.5*d,.87,.131,.131,oak);
        for (const j of sides) box(s*.5,d*.5,j*.5,.149,.149,.149,metal);
      }
      const h=.513*s;
      rod([-.396,h,-.396],[.396,h,.396],.052,brace);
      rod([h,.396,-.396],[h,-.396,.396],.052,brace);
      rod([-.396,-.396,h],[.396,.396,h],.052,brace);
    }
  } else if (type===3) {
    const skin='#e39867', capCol='#ffca16', ink='#17364b', suit='#1457a2';
    function joint([x,y,z],r) {
      const belt=section(x,y,z,r,r,7);
      for(let i=0;i<7;i++) {
        const a=belt[i], b=belt[(i+1)%7];
        tri([x-r,y,z],b,a,skin); tri([x+r,y,z],a,b,skin);
      }
    }
    const roll=-.39*cos(phase-.21);
    const body=(x,w,h,z,r)=>section(x,0,z,w,h,8,r*roll);
    const hip=body(-.12,.147,.104,-.041,.31), waist=body(.106,.129,.091,-.05,.49);
    const chest=body(.396,.191,.131,-.034,.88), neck=body(.549,.078,.069,-.015,1);
    solid(hip,waist,suit); link(waist,chest,skin); link(chest,neck,skin);
    const face=section(.629,0,.006,.094,.109);
    link(neck,face,skin);
    link(face,section(.746,0,.032,.081,.069),skin);
    const band=section(.652,0,.023,.111,.112);
    const crown=section(.746,0,.067,.084,.077);
    const rear=section(.554,0,.048,.076,.068), front=section(.785,0,.073,.031,.032);
    cap(rear,capCol,true); link(rear,band,capCol);
    link(band,crown,capCol); link(crown,front,capCol); cap(front,capCol,false);
    rod([.65,-.107,.014],[.65,.107,.014],.017,ink);
    // Wrist path relative to the rolling shoulder. An elbow pole keeps
    // the recovery high while the underwater pull passes beneath the chest.
    const path=[[.571,.041,-.012],[.41,.167,-.245],[.04,.160,-.431],
      [-.296,.131,-.334],[-.512,.08,-.117],[-.329,.277,.057],
      [.035,.36,.136],[.382,.239,.114]];
    for (const s of sides) {
      rod([.645,s*.099,.019],[.709,s*.083,-.047],.017,ink);
      rod([.694,s*.085,-.035],[.736,s*.057,-.038],.034,'#28cce8',.031,6);
      const t=phase+(s<0?PI:0), kick=3*t;
      const pelvis=[-.068,.083*s,-.044+.023*s*sin(roll)];
      const knee=add(pelvis,[-.39,s*.009,-.013+.085*sin(kick)]);
      const foot=add(knee,[-.376,s*.012,.03+.091*sin(kick-.93)]);
      const hem=add(pelvis,mul(add(knee,mul(pelvis,-1)),.49));
      rod(pelvis,hem,.086,suit,.074,7);
      rod(hem,knee,.074,skin,.051,7); rod(knee,foot,.056,skin,.031,6);
      rod(foot,add(foot,[-.173,-s*.015,-.039]),.03,skin,.039,5);
      const shoulder=[.434,s*.174*cos(roll),-.028+s*.174*sin(roll)];
      const k=((t/tau%1+1)%1)*8, i=Math.floor(k), f=k-i;
      const target=path[i].map((b,j)=>{
        const a=path[(i+7)%8][j],c=path[(i+1)%8][j],d=path[(i+2)%8][j];
        return b+.5*f*(c-a+f*(2*a-5*b+4*c-d+f*(3*b-a-3*c+d)));
      });
      target[1]*=s;
      const u=unit(target), pole=[-.42,s*.65,1.25];
      const v=unit(cross(cross(u,pole),u));
      const len=Math.min(.585,hypot(...target));
      const offset=(len*len+.316**2-.271**2)/(2*len);
      const elbow=add(add(shoulder,mul(u,offset)),mul(v,Math.sqrt(.316**2-offset**2)));
      const wrist=add(shoulder,mul(u,len));
      const fingers=add(wrist,mul(unit(add(wrist,mul(elbow,-1))),.155));
      joint(shoulder,.077); joint(elbow,.055);
      rod(shoulder,elbow,.067,skin,.044,7);
      rod(elbow,wrist,.048,skin,.031,7); rod(wrist,fingers,.035,skin,.026,5);
    }
  }
}
