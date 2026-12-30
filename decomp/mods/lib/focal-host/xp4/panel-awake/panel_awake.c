/* Bodies whose touch panel task runs in every mode a page can open in: capture
 * needs no wake. */
#include "../../include/target/fm_focal_host_panel.h"

void FM_FocalHostPanel_opened(void) {}
void FM_FocalHostPanel_closed(void) {}
void FM_FocalHostPanel_unfold(unsigned short *x, unsigned short *y) { (void)x; (void)y; }
