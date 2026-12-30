/* Production switch selection; only native memory locations become host storage. */
#include "../../../../targets/xt20-211.h"
/* The fake media task fills stock's find record, whose last-write text sits at 0x50; a control
 * run points the library at another field by changing this line. */
#undef XPP_MEDIA_FIND_WRITTEN_AT
#define XPP_MEDIA_FIND_WRITTEN_AT 0x50
extern unsigned char cardio_host_stock[0x100];
extern int cardio_host_drive_index[26];
extern unsigned long cardio_host_drive_exports[26];
#define CARDIO_HOST_STOCK(offset) ((unsigned long)cardio_host_stock + (offset))
#undef XPP_CARDIO_STOCK_TOKENS
#undef XPP_CARDIO_MEDIA_BUSY
#undef XPP_CARDIO_MEDIA_LAST
#undef XPP_CARDIO_MEDIA_HELD
#undef XPP_CARDIO_MEDIA_QUEUE
#undef XPP_CARDIO_MEDIAMSG_CALLBACK
#undef XPP_CARDIO_DRIVE_INDEX
#undef XPP_CARDIO_DRIVE_EXPORTS
#undef XPP_CARDIO_OPEN_EXPORT
#define XPP_CARDIO_STOCK_TOKENS CARDIO_HOST_STOCK(0x00)
#define XPP_CARDIO_MEDIA_BUSY CARDIO_HOST_STOCK(0x40)
#define XPP_CARDIO_MEDIA_LAST CARDIO_HOST_STOCK(0x44)
#define XPP_CARDIO_MEDIA_HELD CARDIO_HOST_STOCK(0x48)
#define XPP_CARDIO_MEDIA_QUEUE CARDIO_HOST_STOCK(0x4c)
#define XPP_CARDIO_MEDIAMSG_CALLBACK CARDIO_HOST_STOCK(0x50)
#define XPP_CARDIO_DRIVE_INDEX ((unsigned long)cardio_host_drive_index)
#define XPP_CARDIO_DRIVE_EXPORTS ((unsigned long)cardio_host_drive_exports)
/* Host function pointers need eight-byte alignment; the native table's
 * four-byte pointer at +0x74 is represented at this host-only offset. */
#define XPP_CARDIO_OPEN_EXPORT 0x78u

