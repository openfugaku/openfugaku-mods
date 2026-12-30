#ifndef FM_XPP_BUG_REPORT_H
#define FM_XPP_BUG_REPORT_H

#include <stdint.h>
#include "../report.h"

enum {
    FM_REPORT_NO_MEMORY = -12,
    FM_REPORT_NO_SD_CARD = -19,
    FM_REPORT_SD_CARD_LOCKED = -30,
    FM_REPORT_SD_CARD_FULL = -28,
    FM_REPORT_SD_CARD_ERROR = -5,
    FM_REPORT_SCREEN_UNAVAILABLE = -95,
};

int FM_ReportSdCardStatus(unsigned int bytes);
int FM_ReportReserveArchive(char **buffer);
void FM_ReportReleaseArchive(void);
struct report_blob *FM_ReportScreenAdd(void);
void FM_ReportCaptureScreen(struct report_blob *screen, char *bmp);
int FM_ReportMenuOpen(void);
int FM_ReportPanelInit(void);
void FM_ReportHostInFocal(void);
int FM_ReportFocalRequest(void);
int FM_ReportFocalActive(void);
int FM_ReportFocalInputOwned(void);
void FM_ReportFocalClose(void);
void FM_ReportFocalStatus(char *text, unsigned int length);
const uint32_t *FM_ReportFocalQr(unsigned int *side, unsigned int *revision);

#endif
