#ifndef FM_RECIPES_CONTINUATION_H
#define FM_RECIPES_CONTINUATION_H

struct FM_CardioJob;
int FM_Recipes_ownsJob(const struct FM_CardioJob *job);
void FM_Recipes_continue(void);

#endif
