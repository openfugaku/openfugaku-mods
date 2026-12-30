#ifndef FM_XPP_CONVERSION_LEASE_H
#define FM_XPP_CONVERSION_LEASE_H

/* For the qualified synchronous RAW CONVERSION plane owner. Release before
 * handing the developed plane back to the stock resize and encode path. */
void *FM_XppGraphics_reserveConversion(unsigned int bytes, unsigned int alignment);
int FM_XppGraphics_releaseConversion(void *storage);

#endif
