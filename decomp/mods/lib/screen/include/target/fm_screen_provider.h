#ifndef FM_SCREEN_PROVIDER_H
#define FM_SCREEN_PROVIDER_H

#include "../fm_screen.h"

struct FM_ScreenCapabilities FM_Screen_providerCapabilities(void);
bool FM_Screen_providerOutputs(struct FM_ScreenOutputs *out);
uint32_t FM_Screen_providerRevision(void);
struct FM_ScreenSession *FM_Screen_providerTake(FM_ScreenOutput output);
void FM_Screen_providerGive(struct FM_ScreenSession *session);
bool FM_Screen_providerShow(struct FM_ScreenSession *session,
                            const struct FM_ScreenLayer *layer, const void *pixels);
bool FM_Screen_providerHide(struct FM_ScreenSession *session, uint32_t layer);
bool FM_Screen_providerScanningOut(const void *pixels);
bool FM_Screen_providerOpacity(struct FM_ScreenSession *session, uint8_t percent);
bool FM_Screen_providerPresent(struct FM_ScreenSession *session,
                               const struct FM_ScreenFrame *frame, uint32_t *reached);
bool FM_Screen_providerReadback(struct FM_ScreenReadback *out);
bool FM_Screen_providerFreeze(struct FM_ScreenSession *session);
void FM_Screen_providerUnfreeze(struct FM_ScreenSession *session);

#endif
