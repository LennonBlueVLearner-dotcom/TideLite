package org.tidelite.probe;

import android.app.Activity;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.opengl.GLES30;
import android.opengl.GLSurfaceView;
import android.os.Bundle;
import android.util.Log;
import android.view.*;
import android.widget.*;
import java.nio.ByteBuffer;
import java.util.Arrays;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicInteger;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

// Independent GLES measurement harness. No UE runtime, network access or storage permissions.
public final class MainActivity extends Activity implements GLSurfaceView.Renderer {
    static { System.loadLibrary("tideprobe"); }
    private static native boolean init();
    private static native void resize(int width, int height);
    private static native void reset(int stage, int mask, float height);
    private static native void frame(float dt, int[] stats);

    private static final String TAG="TideLite";
    private static final String[] LABELS={"baseline","ambient","economy","balanced","detail"};
    private static final String[] NAMES={"仅模型","基础浪","经济","均衡","精细"};
    private static final String[] VIEWS={"全景","快艇","海豚","木箱","泳者"};
    private static final float[] HEIGHTS={0,.75f,2.5f,3.375f};
    private static final String[] WAVES={"静水","微浪","涌浪","大浪"};
    private static final int WHITE=0xfff0fafa, MINT=0xff7df1d2, INK=0xff082930, PANEL=0xdc082632;
    private static final long SECOND=1000000000L;
    private final TextView[] tabs=new TextView[5];
    private GLSurfaceView surface;
    private TextView status, wave, tier, test, table, feedback;
    private int view, level=2, height=1;
    private boolean testing, enabled=true;
    private final AtomicInteger request = new AtomicInteger();
    private volatile boolean paused;

    private int dp(int x){return Math.round(getResources().getDisplayMetrics().density*x);}
    private void panel(TextView t,boolean on){
        GradientDrawable d=new GradientDrawable();
        d.setCornerRadius(dp(11)); d.setColor(on?MINT:PANEL);
        t.setTextColor(on?INK:WHITE); t.setBackground(d);
    }
    private TextView label(String s, int size){
        TextView t=new TextView(this);
        t.setGravity(Gravity.CENTER); t.setText(s); t.setTextSize(size);
        t.setPadding(dp(12),dp(9),dp(12),dp(9));
        t.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL)); panel(t,false);
        return t;
    }
    private TextView button(LinearLayout bar,String s, View.OnClickListener click){
        TextView t=label(s,14); t.setOnClickListener(click); t.setMinHeight(dp(46));
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(-2,-2);
        p.setMargins(dp(2),0,dp(2),0); bar.addView(t,p);
        return t;
    }
    private void refresh(){
        for(int i=0;i<5;++i){tabs[i].setEnabled(!testing);panel(tabs[i],!testing&&i==view);}
        tier.setEnabled(!testing);wave.setEnabled(!testing);
        feedback.setEnabled(!testing); feedback.setText(testing||enabled?"反馈开":"反馈关");
        panel(feedback,!testing&&enabled);
        tier.setText(testing?"自动分档":NAMES[level]+"档");
        wave.setText(testing?"微浪":WAVES[height]);
        test.setText(testing?"中止":"跑分  ·  200 秒"); panel(test,testing);
    }
    private void applyChoice(){
        table.setVisibility(View.GONE);
        refresh();
        request.set(testing ? -1 : (enabled?0:1000)+level*100+height*10+view);
    }
    @Override public void onCreate(Bundle saved){
        super.onCreate(saved);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        FrameLayout root=new FrameLayout(this);
        surface=new GLSurfaceView(this);
        surface.setEGLContextClientVersion(3);
        surface.setEGLConfigChooser(8,8,8,8,16,0);
        root.addView(surface,new FrameLayout.LayoutParams(-1,-1));
        FrameLayout hud=new FrameLayout(this);
        root.addView(hud,new FrameLayout.LayoutParams(-1,-1));
        hud.setOnApplyWindowInsetsListener((v,in)->{
            v.setPadding(dp(10)+in.getSystemWindowInsetLeft(),dp(8)+in.getSystemWindowInsetTop(),
                dp(10)+in.getSystemWindowInsetRight(),dp(8)+in.getSystemWindowInsetBottom());return in;
        });
        status=label("TIDE LITE    /    GLES 3    ·    准备中",13);
        hud.addView(status,new FrameLayout.LayoutParams(-2,-2,Gravity.TOP|Gravity.START));
        table=label("",14);table.setVisibility(View.GONE);
        table.setGravity(Gravity.START);table.setOnClickListener(v->v.setVisibility(View.GONE));
        hud.addView(table,new FrameLayout.LayoutParams(-2,-2,Gravity.CENTER));
        HorizontalScrollView scroll=new HorizontalScrollView(this);
        scroll.setHorizontalScrollBarEnabled(false);
        LinearLayout bar=new LinearLayout(this);scroll.addView(bar);
        hud.addView(scroll,new FrameLayout.LayoutParams(-2,-2,Gravity.BOTTOM|Gravity.CENTER_HORIZONTAL));
        for(int i=0;i<5;++i){
            final int pick=i;
            tabs[i]=button(bar,VIEWS[i],v->{view=pick;height=view==0?1:0;applyChoice();});
        }
        feedback=button(bar,"",v->{enabled=!enabled;applyChoice();});
        wave=button(bar,"",v->{height=(height+1)%4;applyChoice();});
        tier=button(bar,"",v->{level=2+(level-1)%3;applyChoice();});
        test=button(bar,"",v->{testing=!testing;applyChoice();});
        testing=getIntent().getBooleanExtra("bench",false);
        applyChoice();
        surface.setRenderer(this);
        setContentView(root);
    }
    @Override protected void onPause(){
        paused=true;
        if(testing){testing=false;applyChoice();Log.i(TAG,"TIDELITE_ABORT background");}
        surface.onPause();super.onPause();
    }
    @Override protected void onResume(){
        super.onResume();paused=false;surface.onResume();
    }
    private boolean ready, bench;
    private int stage, choice=210, width, pixelsY, n, nu, peak, skip, all;
    private long last, epoch, start, hudTime;
    private int hudFrames;
    private final int[] sample=new int[12], hits=new int[4], drawn=new int[4];
    private final double[] ms=new double[16384], us=new double[16384];
    private String summary="";
    private static final String[] CASES={"boat","exit","entry","crate","swimmer"};
    private static final int[] MASK={1,2,2,4,8}, STEPS={38,9,37,64,34};
    private final ByteBuffer off=ByteBuffer.allocateDirect(384*216*4);
    private final ByteBuffer on=ByteBuffer.allocateDirect(384*216*4);
    private int check=-1, passed;
    // Probe our own GL back buffer only. No system screenshots or storage access.
    // Rewind the scripted path for both renders. All readbacks precede warm-up.
    private void compare(int i){
        int w=Math.min(width,384),h=Math.min(pixelsY,216);
        resize(w,h);
        boolean ok=true;
        for(int run=0;run<2;run++){
            reset(2,MASK[i]|(run==0?16:0),0);
            for(int k=0;k<STEPS[i];++k)frame(.05f,sample);
            ByteBuffer dst=run==0?off:on;
            dst.clear();
            GLES30.glReadPixels(0,0,w,h,GLES30.GL_RGBA,GLES30.GL_UNSIGNED_BYTE,dst);
            int active=0;
            for(int k=0;k<4;k++)if(sample[k+3]>0)active|=1<<k;
            ok&=GLES30.glGetError()==GLES30.GL_NO_ERROR;
            if(run==0)ok&=active==0&&sample[10]==0&&sample[11]==0;
            else ok&=active==MASK[i]&&sample[10]>0&&sample[11]<0;
        }
        int changed=0;
        for(int p=0;p<w*h*4;p+=4){
            for(int c=p;c<p+3;c++)if(Math.abs((off.get(c)&255)-(on.get(c)&255))>=8){
                changed++;break;
            }
        }
        ok&=changed>0;
        if(ok)passed++;
        Log.i(TAG,fmt("TIDELITE_CHECK {\"case\":\"%s\",\"pixels\":%d,\"total\":%d,\"max_mm\":%d,\"min_mm\":%d,\"ok\":%s}",
            CASES[i],changed,w*h,sample[10],sample[11],ok));
        resize(width,pixelsY);
        frame(0,sample);
    }
    private void message(String text){status.post(()->status.setText(text));}
    @Override public void onSurfaceCreated(GL10 gl,EGLConfig config){
        ready=init(); last=0;
        if(!ready){message("GLES 初始化失败，请检查 TideLite 日志");return;}
        request.compareAndSet(0,choice);
    }
    @Override public void onSurfaceChanged(GL10 gl,int w,int h){
        if(ready)resize(w,h);width=w;pixelsY=h;
    }
    private void begin(int index,long now){
        stage=index;n=nu=peak=skip=all=hudFrames=0;
        Arrays.fill(hits,0); Arrays.fill(drawn,0);
        epoch=last=hudTime=now;start=0;
        int obj=choice%10;
        int mask=bench||obj==0?15:1<<(obj-1);
        if(!bench&&choice>=1000)mask|=16;
        reset(index,mask,bench?.75f:HEIGHTS[(choice/10)%10]);
        if(bench)message("TIDE LITE   /   GLES    "+(stage+1)+" / 5    "+NAMES[stage]+"  ·  预热 10 秒");
    }
    private static double pct(double[] sorted,int len,int pc){return sorted[(len*pc-1)/100];}
    private static String fmt(String format,Object... v){return String.format(Locale.US,format,v);}
    private void result(double seconds){
        Arrays.sort(ms,0,n);Arrays.sort(us,0,nu);
        String p50=nu==0?"null":fmt("%.1f",pct(us,nu,50)),p95=nu==0?"null":fmt("%.1f",pct(us,nu,95));
        String json=fmt("{\"label\":\"%s\",\"seconds\":%.6f,\"frames\":%d,\"fps\":%.3f,"
            +"\"frame_p50_ms\":%.4f,\"frame_p95_ms\":%.4f,\"frame_p99_ms\":%.4f,\"frame_max_ms\":%.4f,"
            +"\"updates\":%d,\"update_hz\":%.3f,\"update_p50_us\":%s,\"update_p95_us\":%s,"
            +"\"peak_visits\":%d,\"skipped\":%d,\"drawn\":%s,\"hit_updates\":%s,\"all4_updates\":%d,"
            +"\"side\":%d,\"visit_limit\":%d,\"target_hz\":%d,\"width\":%d,\"height\":%d}",
            LABELS[stage],seconds,n,n/seconds,pct(ms,n,50),pct(ms,n,95),pct(ms,n,99),ms[n-1],
            nu,nu/seconds,p50,p95,peak,skip,Arrays.toString(drawn),Arrays.toString(hits),all,
            sample[7],sample[8],sample[9],width,pixelsY);
        Log.i(TAG,"TIDELITE_RESULT "+json);
        summary+=fmt("\n%s     %.1f fps    ·    %.2f ms    ·    %s",NAMES[stage],n/seconds,pct(ms,n,95),nu==0?"—":p95+" μs");
    }
    @Override public void onDrawFrame(GL10 gl){
        if(!ready||paused)return;
        long now=System.nanoTime();
        int cmd=request.getAndSet(0);
        if(cmd!=0){
            bench=cmd==-1;check=-1;
            if(bench){
                Log.i(TAG,"TIDELITE_START platform=AndroidGLES warmup=10 duration=30 size="+width+"x"+pixelsY+
                    " renderer="+GLES30.glGetString(GLES30.GL_RENDERER));
                check=0;passed=0;message("TIDE LITE    /    四类交互画面对照");
            }else choice=cmd;
            if(!bench)begin(choice/100%10,now);
        }
        if(check>=0){
            compare(check++);
            if(check==CASES.length){
                check=-1;
                summary="GLES  ·  交互 "+passed+"/5  ·  帧率  /  帧间隔 P95  /  更新 P95";
                begin(0,System.nanoTime());
            }
            return;
        }
        long gap=now-last;last=now;
        frame(Math.min(.25f,gap*1e-9f),sample);
        if(!bench){
            ++hudFrames;
            if(now-hudTime>=SECOND){
                message(fmt("TIDE LITE    /    GLES    %.1f fps    ·    %d Hz    ·    %+.1f ~ %+.1f cm",
                    hudFrames*1e9/(now-hudTime),sample[9],sample[11]*.1,sample[10]*.1));
                hudTime=now;hudFrames=0;
            }
            return;
        }
        if(start==0){
            if(now-epoch>=10*SECOND){
                start=now;
                message("TIDE LITE   /   GLES    "+(stage+1)+" / 5    "+NAMES[stage]+"  ·  采集 30 秒");
            }
            return;
        }
        if(n==ms.length||gap<=0){
            Log.e(TAG,"TIDELITE_ABORT clock_or_buffer");
            bench=false;runOnUiThread(()->{testing=false;applyChoice();});return;
        }
        ms[n++]=gap*1e-6;
        if(sample[0]>=0&&stage>0){
            us[nu++]=sample[0];peak=Math.max(peak,sample[1]);skip+=sample[2];
            int kinds=0;
            for(int k=0;k<4;k++){
                drawn[k]+=sample[k+3];
                if(sample[k+3]>0){hits[k]++;kinds++;}
            }
            if(kinds==4)all++;
        }
        if(now-start>=30*SECOND){
            result((now-start)*1e-9);
            if(stage<4)begin(stage+1,System.nanoTime());
            else{
                Log.i(TAG,"TIDELITE_DONE");bench=false;
                final String report=summary+"\n轻触关闭   ·   GLES 帧回调，非 UE 或 GPU 耗时";
                begin(choice/100%10,System.nanoTime());
                runOnUiThread(()->{testing=false;refresh();table.setText(report);table.setVisibility(View.VISIBLE);});
            }
        }
    }
}
