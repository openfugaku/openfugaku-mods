#include "x70mod.h"
#include "x70_metering.h"

static const struct metering_policy *policies[METERING_POLICY_CAPACITY] X70_SHARED;
static unsigned int features[METERING_POLICY_CAPACITY] X70_SHARED;
int fm_feature_hidden(unsigned int key) __attribute__((weak));
static int shown(unsigned int i)
{ return !features[i] || !fm_feature_hidden || !fm_feature_hidden(features[i]); }
static unsigned int policy_count X70_SHARED;

int metering_register_policy(const struct metering_policy *policy)
{ return metering_register_policy_feature(policy, 0); }
int metering_register_policy_feature(const struct metering_policy *policy, unsigned int feature)
{
    unsigned int i,position;
    if(!policy || !policy->active || !policy->replace) return 0;
    for(i=0;i<policy_count;++i) {
        if(policies[i]==policy) return 1;
        if(policies[i]->priority==policy->priority) return 0;
    }
    if(policy_count==METERING_POLICY_CAPACITY) return 0;
    for(position=0;position<policy_count;++position)
        if(policies[position]->priority<policy->priority) break;
    for(i=policy_count;i>position;--i) { policies[i]=policies[i-1]; features[i]=features[i-1]; }
    policies[position]=policy;
    features[position]=feature;
    ++policy_count;
    return 1;
}

int metering_evaluate(const struct metering_sample *sample,struct metering_result *result)
{
    unsigned int i;
    if(!sample || !sample->luma || !result) return 0;
    for(i=0;i<policy_count;++i) {
        if(!shown(i) || !policies[i]->active(sample->mode)) continue;
        struct metering_result candidate={0};
        if(policies[i]->replace(sample,&candidate)) {
            if(candidate.value>32767) candidate.value=32767;
            if(candidate.value<-32768) candidate.value=-32768;
            *result=candidate;
            return 1;
        }
    }
    return 0;
}
/* Each registered policy: highlight-meter/meter.c, raw-exposure/policy.c. */
FM_CORE1_DISPATCH(metering_evaluate);

int metering_needs_grid(unsigned int mode)
{
    unsigned int i;
    for(i=0;i<policy_count;++i) if(shown(i) && policies[i]->active(mode)) return 1;
    return 0;
}
FM_CORE1_DISPATCH(metering_needs_grid);

unsigned int metering_selection_flags(void)
{
    unsigned int i,flags=0;
    for(i=0;i<policy_count;++i)
        if(shown(i) && policies[i]->selection_flags)
            flags|=policies[i]->selection_flags()&METERING_JOB_FLAGS;
    return flags;
}
FM_CORE1_DISPATCH(metering_selection_flags);

int metering_over_faces(void)
{
    unsigned int i;
    for(i=0;i<policy_count;++i)
        if(shown(i) && policies[i]->over_faces && policies[i]->over_faces()) return 1;
    return 0;
}
