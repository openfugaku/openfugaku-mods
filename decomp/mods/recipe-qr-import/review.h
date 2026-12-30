#ifndef FM_RECIPE_QR_REVIEW_H
#define FM_RECIPE_QR_REVIEW_H

int FM_RecipeQr_offerAction(const unsigned char *code, unsigned int length, int held);
int FM_RecipeQr_offer(const char *json, int length, int held, const char *settings_id);
void FM_RecipeQr_noDetection(void);
int FM_RecipeQr_reviewBlocksScan(void);
void FM_RecipeQr_reviewEnable(int enable);

#endif
