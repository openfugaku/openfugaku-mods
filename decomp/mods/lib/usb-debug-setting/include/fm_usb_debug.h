#ifndef FM_USB_DEBUG_H
#define FM_USB_DEBUG_H

enum { USB_DEBUG_CONFIG = 0xf7 };

unsigned int FM_UsbDebug_read(void);
void FM_UsbDebug_apply(unsigned int enabled);

#endif
