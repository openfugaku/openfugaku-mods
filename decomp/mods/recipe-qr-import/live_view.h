#ifndef FM_RECIPE_QR_LIVE_VIEW_H
#define FM_RECIPE_QR_LIVE_VIEW_H

/* Called only after stock accepts the held review's image action. */
int FM_RecipeQr_finishOnce(void);

enum FM_RecipeQrDetection {
    FM_QR_FOCUS_LOCK, FM_QR_FULL_PRESS, FM_QR_CONTINUOUS,
};

enum FM_RecipeQrDetection FM_RecipeQr_detectWhen(void);

/* Task context. Calls may arrive while the worker is decoding a frame. */
void FM_RecipeQr_liveViewEnable(int enable);
void FM_RecipeQr_resumeAfterReview(void);
void FM_RecipeQr_reviewPresented(void);

#endif
