/* Host build of lib/cardio with the guarded switches a Cortex-A7 SD card target can set
 * (the x100f-212 set): every stock address is a host array the harness drives.
 */
#ifndef CARDIO_HOST_GUARDED_TARGET_H
#define CARDIO_HOST_GUARDED_TARGET_H

extern unsigned char cardio_host_stock[0x100];
extern int cardio_host_drive_index[26];
extern unsigned long cardio_host_drive_exports[26];
extern unsigned int cardio_host_fs_map[32];
extern unsigned char *cardio_host_fs_slots;
extern unsigned int cardio_host_fs_slot_last;

#define CARDIO_HOST_STOCK(offset) ((unsigned long)cardio_host_stock + (offset))

#define XPP_CARDIO_NO_LIST 1
#define XPP_CARDIO_WATCHDOG 1
#define XPP_CARDIO_REQUEST_TIMEOUT_MS 5000u
#define XPP_CARDIO_MAX_LEAKS 4
#define XPP_CARDIO_STOCK_GATE 1
#define XPP_CARDIO_STOCK_TOKENS CARDIO_HOST_STOCK(0x00)
#define XPP_CARDIO_MEDIA_BUSY CARDIO_HOST_STOCK(0x40)
#define XPP_CARDIO_MEDIA_LAST CARDIO_HOST_STOCK(0x44)
#define XPP_CARDIO_MEDIA_HELD CARDIO_HOST_STOCK(0x48)
#define XPP_CARDIO_MEDIA_QUIET_MS 2000
#define XPP_CARDIO_SHOT_QUIET_MS 2000u
#define XPP_CARDIO_CAPTURE_STATE CARDIO_HOST_STOCK(0x50)
#define XPP_CARDIO_UI_STATE CARDIO_HOST_STOCK(0x52)
#define XPP_CARDIO_BANK1_FLAG CARDIO_HOST_STOCK(0x54)
#define XPP_CARDIO_S1_PIN 0u
#define XPP_CARDIO_DCF_COUNTERS CARDIO_HOST_STOCK(0x58)
#define XPP_CARDIO_SCAN_PHASE CARDIO_HOST_STOCK(0x5c)
#define XPP_CARDIO_SCAN_STEADY_MS 30000u
#define XPP_CARDIO_ASYNC_OPEN 1
#define XPP_CARDIO_TASK_ISSUE 1
#define XPP_CARDIO_DRIVE_INDEX ((unsigned long)cardio_host_drive_index)
#define XPP_CARDIO_DRIVE_EXPORTS ((unsigned long)cardio_host_drive_exports)
#define XPP_CARDIO_OPEN_EXPORT 0x78
#define XPP_CARDIO_STILL_OPEN 1
#define XPP_FS_HANDLE_MAP ((unsigned long)cardio_host_fs_map)
#define XPP_FS_SLOTS ((unsigned long)&cardio_host_fs_slots)
#define XPP_FS_SLOT_LAST ((unsigned long)&cardio_host_fs_slot_last)
#define XPP_CARDIO_EXEC_GATE 1

#endif
