#include "auto.h"
static int fail(struct software_nd_auto *s,int error)
{ s->phase=ND_AUTO_ERROR;s->error=error<0?error:-5;return s->error; }
static int restore(struct software_nd_auto *s)
{ s->phase=ND_AUTO_CANCELED;s->token=0;return ND_AUTO_RESTORE; }
int software_nd_auto_begin(struct software_nd_auto *s,unsigned int generation,
    int manual,unsigned int mask,const int tv[SOFTWARE_ND_CANDIDATES])
{
    unsigned int i;
    if(!s || !generation || !tv || !mask || mask&~((1u<<SOFTWARE_ND_CANDIDATES)-1) || (manual!=0 && manual!=1))return -22;
    if(s->phase==ND_AUTO_PUBLISH || s->phase==ND_AUTO_SETTINGS || s->phase==ND_AUTO_FEEDBACK)return -16;
    *s=(struct software_nd_auto){.phase=ND_AUTO_PUBLISH,.generation=generation,.mask=mask,.manual=(unsigned int)manual};
    for(i=0;i<SOFTWARE_ND_CANDIDATES;i++)s->tv[i]=tv[i];
    s->index=SOFTWARE_ND_CANDIDATES-1;while(!(mask&(1u<<s->index)))--s->index;
    return ND_AUTO_APPLY;
}
int software_nd_auto_requested(struct software_nd_auto *s,unsigned int token,int status)
{
    if(!s || s->phase!=ND_AUTO_PUBLISH)return -22;
    if(status)return fail(s,status);
    if(token>>16!=0x20d)return fail(s,-22);
    s->token=token;s->phase=ND_AUTO_SETTINGS;return 0;
}
int software_nd_auto_completed(struct software_nd_auto *s,unsigned int token,
    unsigned int generation,unsigned int counter)
{
    if(!s)return -22;
    if(s->phase!=ND_AUTO_SETTINGS || token!=s->token)return 0;
    s->token=0;
    if(generation!=s->generation){s->error=-116;s->cancel=1;}
    if(s->cancel)return restore(s);
    s->baseline=counter;s->phase=ND_AUTO_FEEDBACK;return 0;
}
int software_nd_auto_cancel(struct software_nd_auto *s,int reason)
{
    if(!s || reason>0)return -22;
    if(s->phase!=ND_AUTO_PUBLISH && s->phase!=ND_AUTO_SETTINGS && s->phase!=ND_AUTO_FEEDBACK)return 0;
    s->cancel=1;s->error=reason;
    return s->phase==ND_AUTO_SETTINGS ? ND_AUTO_WAIT : restore(s);
}
int software_nd_auto_feedback(struct software_nd_auto *s,unsigned int generation,
    unsigned int counter,int tv,int status,int residual)
{
    unsigned int selected,i;
    int result;
    if(!s)return -22;
    if(s->phase!=ND_AUTO_FEEDBACK)return 0;
    if(generation!=s->generation){s->error=-116;return restore(s);}
    if(!(counter-s->baseline) || counter-s->baseline>0x7fffffffu || tv!=s->tv[s->index])return 0;
    if((status!=0 && status!=1 && status!=2 && status!=3 && status!=5) || residual < -300 || residual > 300)
        return fail(s,-22);
    s->candidates[s->index]=(struct software_nd_feedback){1,s->generation,s->generation,status,residual};
    if(!s->finalizing && s->index) {
        i=s->index;
        while(i) {--i;if(s->mask&(1u<<i)){s->index=i;s->phase=ND_AUTO_PUBLISH;return ND_AUTO_APPLY;}}
    }
    result=software_nd_choose_auto(s->candidates,s->generation,(int)s->manual,&selected);
    if(result)return fail(s,result);
    s->selected=selected;
    if(selected!=s->index) {
        if(++s->finalizations>SOFTWARE_ND_CANDIDATES)return fail(s,-11);
        s->finalizing=1;s->index=selected;s->phase=ND_AUTO_PUBLISH;return ND_AUTO_APPLY;
    }
    s->phase=ND_AUTO_READY;return ND_AUTO_RESOLVED;
}
