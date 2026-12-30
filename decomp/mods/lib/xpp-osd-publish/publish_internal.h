#ifndef XPP_OSD_PUBLISH_INTERNAL_H
#define XPP_OSD_PUBLISH_INTERNAL_H

#include <stdint.h>

/* Called by the XPP stock output adapter. destination is the buffer passed
 * to the stock function, never a separately selected or retained OSD slot.
 * output_key selects the hardware output. The layer extent gives the packed row pitch. */
int xpp_osd_publish_on_stock_output(unsigned int mode, unsigned int destination,
                                    unsigned int output_key, uint16_t width, uint16_t height);
void xpp_osd_publish_redraw_complete(void);
void xpp_osd_publish_target_request_redraw(void);
unsigned int xpp_osd_publish_output_handoff_observe(unsigned int mode,
                                                     unsigned int output_key);
void xpp_osd_publish_output_handoff_on_copy(unsigned int mode,
    unsigned int sequence, unsigned int output_key, unsigned int generation);
void xpp_osd_publish_on_frame_commit(unsigned int mode, unsigned int output_key);
void xpp_osd_publish_on_frame_shown(unsigned int mode, unsigned int output_key);
void xpp_osd_publish_output_observed(unsigned int mode);

#endif
