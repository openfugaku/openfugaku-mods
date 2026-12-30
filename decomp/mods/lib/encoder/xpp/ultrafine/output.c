/* XPP allocation layout and request fields; policy is shared with lib/encoder.
 * Static and native evidence: output-boundary.md. */
#include "x70mod.h"
#include "../../include/fm_still_jpeg_ultrafine.h"
#include "../../include/target/fm_ultrafine_port.h"
#include "../../include/jpeg_output_capacity.h"

extern char jpeg_background_output_size_site[], jpeg_current_output_size_site[];
extern unsigned int record_background_operation_memory_size(void *, unsigned int, int);
extern unsigned int conversion_lookup_buffer_size(int, int, int);

#ifdef XPP_JPEG_MAX_XE3
#define JPEG_OUTPUT_GROUP 0x26u
#define JPEG_OUTPUT_RECORD_SEMAPHORE 0x78u
#define JPEG_OUTPUT_RECORD_VOLATILE volatile
extern int jpeg_output_record_take(unsigned int resource, int timeout);
extern int jpeg_output_record_release(unsigned int resource);

static int stock_fine_size(int kind, int format, int aspect)
{
    return (unsigned int)kind <= 2u && format == 1 && (unsigned int)aspect - 1u <= 2u;
}
#else
#define JPEG_OUTPUT_GROUP 0x27u
#define JPEG_OUTPUT_RECORD_VOLATILE
#endif

unsigned int jpeg_output_allocation(void *context, unsigned int operation, int variant)
{
    unsigned int bytes = record_background_operation_memory_size(context, operation, variant);
    if (!FM_StillJpeg_ultrafineSelected() || operation != JPEG_OUTPUT_GROUP ||
        (variant != 8 && variant != 9) || !bytes)
        return bytes;
#ifdef XPP_JPEG_MAX_XE3
    const unsigned char *shot = *(const unsigned char *const *)context;
    /* Preserve the stock special reservation and non-FINE formats. */
    if ((shot[0x2c00] == 1 && shot[0x3b5] == 1) ||
        !stock_fine_size(shot[0x79e], shot[0x369], shot[0x362]))
        return bytes;
#endif
    return JPEG_ULTRA_FINE_FILE_BYTES;
}
FM_HOOK_BL(jpeg_background_output_size_site, jpeg_output_allocation);

unsigned int jpeg_current_output_allocation(int kind, int format, int aspect)
{
    unsigned int bytes = conversion_lookup_buffer_size(kind, format, aspect);
#ifdef XPP_JPEG_MAX_XE3
    if (!stock_fine_size(kind, format, aspect)) return bytes;
#endif
    return FM_StillJpeg_ultrafineSelected() && bytes ? JPEG_ULTRA_FINE_FILE_BYTES : bytes;
}
/* First call is the main mode-8 reservation; the second is mode-10 preview. */
FM_HOOK_BL(jpeg_current_output_size_site, jpeg_current_output_allocation);

struct jpeg_output_record {
    short frame;
    unsigned char group, mode;
    short code;
    unsigned short reserved;
    unsigned int payload[7];
};
_Static_assert(sizeof(struct jpeg_output_record) == 36, "XPP allocation record stride");
typedef const JPEG_OUTPUT_RECORD_VOLATILE struct jpeg_output_record jpeg_output_record_view;
extern jpeg_output_record_view record_group_object_records[512];
X70_SHARED unsigned int jpeg_output_reserved, jpeg_output_base, jpeg_output_owner;

static unsigned int jpeg_output_records_capacity(
    jpeg_output_record_view *records, unsigned int destination)
{
    unsigned int i, capacity = 0;
#ifdef XPP_JPEG_MAX_XE3
    jpeg_output_record_view *owner = 0;
#endif
    for (i = 0; i < 512; ++i) {
        jpeg_output_record_view *record = &records[i];
        unsigned int base, bytes, available;
        int main;
        if (!record->frame) break;
        if (record->frame < 0 || record->code <= 0 || record->group != JPEG_OUTPUT_GROUP)
            continue;
        base = record->payload[1];
        bytes = record->payload[2];
        /* These are addresses in the separate 1 GiB DRAM bank, not low-RAM
         * aliases. Applying X70's top-bit mask would lose their identity. */
        if (base < 0x80000000u) continue;
        main = (record->mode == 8 || record->mode == 9) && record->payload[0] == 1 &&
               record->payload[6] == (1u << 24);
#ifdef XPP_JPEG_MAX_XE3
        if (destination < base || destination - base >= bytes) continue;
        /* The RAF preview reuses the JPEG request and template. Only the saved
         * JPEG owns a main allocation. Refuse even a single enclosing preview
         * record, or a main record with only its stock reservation. */
        if (!main || bytes != JPEG_ULTRA_FINE_FILE_BYTES || ((base | destination) & 7u))
            return 0;
#else
        if (!main) continue;
#endif
        available = jpeg_output_extent_capacity(destination, base, bytes,
                                                JPEG_ULTRA_FINE_FILE_BYTES, 0xc0000000u);
#ifdef XPP_JPEG_MAX_XE3
        if (!available) return 0;
        owner = record;
#else
        if (!available) continue;
#endif
        if (capacity) return 0;
        capacity = available;
#ifndef XPP_JPEG_MAX_XE3
        jpeg_output_reserved = bytes;
        jpeg_output_base = base;
        jpeg_output_owner = (unsigned short)record->frame;
#endif
    }
#ifdef XPP_JPEG_MAX_XE3
    if (owner) {
        jpeg_output_reserved = owner->payload[2];
        jpeg_output_base = owner->payload[1];
        jpeg_output_owner = (unsigned short)owner->frame;
    }
#endif
    return capacity;
}

unsigned int jpeg_owned_output_capacity(unsigned int destination)
{
#ifdef XPP_JPEG_MAX_XE3
    /* Keep publication/removal serialized with this scan. A busy record table
     * keeps stock settings without waiting for another capture task. */
    if (jpeg_output_record_take(JPEG_OUTPUT_RECORD_SEMAPHORE, 0)) return 0;
    unsigned int capacity = jpeg_output_records_capacity(record_group_object_records, destination);
    if (jpeg_output_record_release(JPEG_OUTPUT_RECORD_SEMAPHORE)) return 0;
    return capacity;
#else
    return jpeg_output_records_capacity(record_group_object_records, destination);
#endif
}

void jpeg_prepare_output_bound(unsigned int request, unsigned int capacity)
{
    volatile unsigned int *words = (volatile unsigned int *)request;
    unsigned int target;
    if (!capacity) return;
    words[0xbc / 4] = capacity;
    words[0xc0 / 4] = capacity;
    target = jpeg_output_retry_target(capacity);
    *(volatile unsigned int *)(words[0x10 / 4] + 4) = target;
    *(volatile unsigned int *)words[0x14 / 4] = jpeg_output_retry_threshold(target);
}
