/* The recording drive (drive A). */
#ifndef FM_RECORDING_DRIVE_H
#define FM_RECORDING_DRIVE_H

/* The USB mass-storage disk behind the camera's USB host port is drive A. Stock then records, plays back and formats
 * on the disk, and the SD card is not visible to the camera. The disk must be self-powered; it may be plugged in
 * before or after power-on and unplugged again. While no disk is attached the SD card is drive A, and a disk that
 * appears later takes its place; neither change happens during a recording. The implementation's patches are part of the image and are present
 * from boot, so a feature asks once, at file scope. */
void FM_RecordingDriveUsb(void);
#define FM_RECORDING_DRIVE_USB \
    static void (*const fm_recording_drive_usb)(void) __attribute__((used)) = FM_RecordingDriveUsb

#endif
