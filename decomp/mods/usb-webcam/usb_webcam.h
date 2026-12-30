#ifndef USB_WEBCAM_H
#define USB_WEBCAM_H

/* The USB WEBCAM row: 0 OFF, 1 ON. OFF at every power-on; never saved. */
int FM_UsbWebcam_row(void);
/* Set the row. Takes effect at the next cable plug, also when a cable is in:
 * that connection stays what it is until the cable is out. ON needs no other
 * setting: while the row is ON the camera sets every connection up as the
 * kind the webcam takes, and the user's connection mode setting stays as
 * the user chose it. */
void FM_UsbWebcam_setRow(int on);
/* Offer the webcam function to the camera's USB port; once, at start-up. */
void FM_UsbWebcam_offer(void);

#endif
