/* Host oracle for interpolation and pass guards. No firmware execution. */
#include <assert.h>
#include "../engine.c"
/* Past +2 is lib/film-engine's (test_x100vi_hs.py). */
void FM_FilmExr2_extendTone(void *dev,unsigned short *out,int h,int s){(void)dev;(void)out;(void)h;(void)s;}
void FM_FilmEngine_contribute(FM_FilmContribution *contribution) { (void)contribution; }
static unsigned short anchors[5][5][22];
static int calls;
static int selection[3]={99,99,99};
int tone_steps_current(unsigned int axis,int fallback){return selection[axis]==99?fallback:selection[axis];}
int ui_query_configuration_either_nonzero(int a,int b){(void)b;return a;}
void scan_set_checked_kind(struct scan_options *o,int v,int a,int b){(void)a;(void)b;o->option_0fc=v;}
void scan_set_shadow_kind(struct scan_options *o,int v,int a,int b){(void)a;(void)b;o->option_100=v;}
void scan_set_option_110(struct scan_options *o,int v,int a,int b)
{static const int translated[]={2,2,0,1,4,3};(void)b;o->option_110=a?translated[v]:2;}
void scan_compute_color_gain(unsigned char *out,const struct scan_options *o)
{static const unsigned char gains[]={141,134,128,121,115};*out=gains[o->option_110];}
void scan_compute_export_value(const struct scan_options *o,unsigned short *out)
{unsigned int i;calls++;for(i=0;i<22;i++)out[i]=anchors[o->option_0fc][o->option_100][i];}
int main(void)
{
    struct scan_options options={0};unsigned short out[22];int h,s,i,a,b;
    for(h=0;h<5;h++)for(s=0;s<5;s++)for(i=0;i<22;i++)
        anchors[h][s][i]=(unsigned short)((h*13267+s*7213+i*3721)%65536);
    for(h=-4;h<=4;h++)for(s=-4;s<=4;s++){
        int nh=h%2?2:1,ns=s%2?2:1;
        tone_steps_pass[0]=h;tone_steps_pass[1]=s;options.option_0fc=2-h/2;options.option_100=2-s/2;calls=0;
        tone_steps_export(&options,out);
        assert(calls==nh*ns);
        assert(options.option_0fc==2-h/2 && options.option_100==2-s/2);
        for(i=0;i<22;i++){
            unsigned int sum=0;
            for(a=0;a<nh;a++)for(b=0;b<ns;b++)
                sum+=anchors[2-h/2-a*(h>0?1:-1)][2-s/2-b*(s>0?1:-1)][i];
            assert(out[i]==(sum+nh*ns/2)/(nh*ns));
        }
    }
    /* A pass with another stock input cannot consume the last half step. */
    tone_steps_pass[0]=3;tone_steps_pass[1]=-3;options.option_0fc=0;options.option_100=4;calls=0;
    tone_steps_export(&options,out);assert(calls==1);
    for(i=0;i<22;i++)assert(out[i]==anchors[0][4][i]);
    for(i=-4;i<=4;i++){
        unsigned char gain;static const int expected[]={102,109,115,121,128,134,141,147,154};
        tone_steps_pass[2]=i;options.option_110=i>2?0:i< -2?4:2-i;
        color_gain(&gain,&options);assert(gain==expected[i+4]);
    }
    selection[0]=1;
    highlight(&options,2,1,0);assert(tone_steps_pass[0]==1);
    highlight(&options,2,0,0);assert(tone_steps_pass[0]==0);
    highlight(&options,0,1,0);assert(tone_steps_pass[0]==4);
    selection[2]=4;
    color(&options,2,1,0);assert(tone_steps_pass[2]==4);
    color(&options,4,1,0);assert(tone_steps_pass[2]==0);
    color(&options,2,0,0);assert(tone_steps_pass[2]==0);
    selection[1]=-3;
    shadow(&options,3,1,0);assert(tone_steps_pass[1]==-3);
    shadow(&options,2,1,0);assert(tone_steps_pass[1]==0);
    /* Stale until an import latches the live selection, whatever the stock
     * option underneath; never stale for an unchanged selection. */
    selection[0]=selection[1]=selection[2]=99;
    highlight(&options,2,1,0);shadow(&options,2,1,0);color(&options,2,1,0);
    assert(!tone_steps_stale(0) && !tone_steps_stale(1) && !tone_steps_stale(2));
    selection[1]=1;assert(tone_steps_stale(1) && !tone_steps_stale(0));
    shadow(&options,2,1,0);assert(!tone_steps_stale(1) && tone_steps_pass[1]==1);
    selection[1]=3;assert(tone_steps_stale(1));
    shadow(&options,1,0,0);assert(!tone_steps_stale(1));
    selection[1]=99;assert(tone_steps_stale(1));
    shadow(&options,2,1,0);assert(!tone_steps_stale(1) && tone_steps_pass[1]==0);
    selection[2]=3;assert(tone_steps_stale(2));
    color(&options,2,1,0);assert(!tone_steps_stale(2) && tone_steps_pass[2]==3);
    assert(!tone_steps_stale(3));
    return 0;
}
