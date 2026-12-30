/* X-Processor 4 output allocation layout and request fields; policy is shared with the X70 and
 * X-Processor Pro counterparts. The shot state's offsets, the main
 * records' mode, the record semaphore and the end of the output slots are target facts
 * (XPP_JPEG_OUTPUT_*, XPP_JPEG_SHOT_*). Static evidence: README.md. */
#include "x70mod.h"
#include "../../include/fm_still_jpeg_ultrafine.h"
#include "../../include/target/fm_ultrafine_port.h"
#include "../../include/jpeg_output_capacity.h"

#define JPEG_OUTPUT_GROUP 0x2bu

extern unsigned int record_background_operation_memory_size(void *, unsigned int, int, void *);
extern unsigned int conversion_lookup_buffer_size(int, int, int);
extern int jpeg_output_record_take(unsigned int resource, int timeout);
extern int jpeg_output_record_release(unsigned int resource);
extern char jpeg_background_output_size_site[], jpeg_current_output_size_site[];

/* The stock sizes (conversion_lookup_buffer_size's table) cover kind 0..3 (L, M, S, the 1.25x size),
 * format 1 (FINE) and 0 (NORMAL), aspect 1..3. Only the FINE sizes of L, M and S are replaced. */
static int stock_fine_size(int kind, int format, int aspect)
{
    return (unsigned int)kind <= 2u && format == 1 && (unsigned int)aspect - 1u <= 2u;
}

/* The two main records of the group, primary and second; the mode after them is the preview's. */
static int main_mode(int mode)
{
    return mode == XPP_JPEG_OUTPUT_MAIN_MODE || mode == XPP_JPEG_OUTPUT_MAIN_MODE + 1;
}

/* The background open's size (record_background_operation_memory_size): operation 0x2b is the JPEG
 * output group, variant the record's mode. context -> shot state. Some bodies pass a fourth argument,
 * the slot description of the operations that have one. */
unsigned int jpeg_output_allocation(void *context, unsigned int operation, int variant, void *slot)
{
    unsigned int bytes = record_background_operation_memory_size(context, operation, variant, slot);
    const unsigned char *shot;
    if (!FM_StillJpeg_ultrafineSelected() || operation != JPEG_OUTPUT_GROUP ||
        !main_mode(variant) || !bytes)
        return bytes;
    shot = *(const unsigned char *const *)context;
    /* Preserve non-FINE formats and every reservation stock did not take from its size table. */
    if ((shot[XPP_JPEG_SHOT_SPECIAL_OFFSET] == 1 && shot[XPP_JPEG_SHOT_SPECIAL_KIND_OFFSET] == 1) ||
        !stock_fine_size(shot[XPP_JPEG_SHOT_SIZE_OFFSET], shot[XPP_JPEG_SHOT_FORMAT_OFFSET],
                         shot[XPP_JPEG_SHOT_ASPECT_OFFSET]) ||
        bytes != conversion_lookup_buffer_size(shot[XPP_JPEG_SHOT_SIZE_OFFSET], shot[XPP_JPEG_SHOT_FORMAT_OFFSET],
                                               shot[XPP_JPEG_SHOT_ASPECT_OFFSET]))
        return bytes;
    return JPEG_ULTRA_FINE_FILE_BYTES;
}
FM_HOOK_BL(jpeg_background_output_size_site, jpeg_output_allocation);

/* The current frame's main reservation (the second lookup is the preview's). */
unsigned int jpeg_current_output_allocation(int kind, int format, int aspect)
{
    unsigned int bytes = conversion_lookup_buffer_size(kind, format, aspect);
    if (!stock_fine_size(kind, format, aspect)) return bytes;
    return FM_StillJpeg_ultrafineSelected() && bytes ? JPEG_ULTRA_FINE_FILE_BYTES : bytes;
}
FM_HOOK_BL(jpeg_current_output_size_site, jpeg_current_output_allocation);

/* The group-object records: 36 bytes, a signed frame, the group and mode bytes, a signed code and
 * seven payload words (payload[0] the DRAM bank, [1] the base, [2] the requested bytes, [6] the
 * slot descriptor's last word). Groups above 0x18 use the 512-entry array that
 * record_group_object_records names. */
struct jpeg_output_record {
    short frame;
    unsigned char group, mode;
    short code;
    unsigned short reserved;
    unsigned int payload[7];
};
_Static_assert(sizeof(struct jpeg_output_record) == 36, "X-Processor 4 allocation record stride");
typedef const volatile struct jpeg_output_record jpeg_output_record_view;
extern jpeg_output_record_view record_group_object_records[512];
X70_SHARED unsigned int jpeg_output_reserved, jpeg_output_base, jpeg_output_owner;

static unsigned int jpeg_output_records_capacity(
    jpeg_output_record_view *records, unsigned int destination)
{
    unsigned int i, capacity = 0;
    jpeg_output_record_view *owner = 0;
    for (i = 0; i < 512; ++i) {
        jpeg_output_record_view *record = &records[i];
        unsigned int base, bytes, available;
        int main;
        if (!record->frame) break;
        if (record->frame < 0 || record->code <= 0 || record->group != JPEG_OUTPUT_GROUP)
            continue;
        base = record->payload[1];
        bytes = record->payload[2];
        if (destination < base || destination - base >= bytes) continue;
        /* A RAF preview reuses the JPEG request and template. Only the saved JPEG owns a main
         * allocation. Refuse even a single enclosing preview record, or a main record with only
         * its stock reservation. */
        main = main_mode(record->mode) && record->payload[6] == 4;
        if (!main || bytes != JPEG_ULTRA_FINE_FILE_BYTES || ((base | destination) & 7u))
            return 0;
        available = jpeg_output_extent_capacity(destination, base, bytes,
                                                JPEG_ULTRA_FINE_FILE_BYTES, XPP_JPEG_OUTPUT_DRAM_END);
        if (!available || capacity) return 0;
        capacity = available;
        owner = record;
    }
    if (owner) {
        jpeg_output_reserved = owner->payload[2];
        jpeg_output_base = owner->payload[1];
        jpeg_output_owner = (unsigned short)owner->frame;
    }
    return capacity;
}

unsigned int jpeg_owned_output_capacity(unsigned int destination)
{
    unsigned int capacity;
    /* Keep publication/removal serialized with this scan. A busy record table keeps stock settings
     * without waiting for another capture task. */
    if (jpeg_output_record_take(XPP_JPEG_OUTPUT_SEMAPHORE, 0)) return 0;
    capacity = jpeg_output_records_capacity(record_group_object_records, destination);
    if (jpeg_output_record_release(XPP_JPEG_OUTPUT_SEMAPHORE)) return 0;
    return capacity;
}

/* The request's capacity (programmed into the encoder) and acceptance bound, the descriptor's retry
 * target (+0x10 -> word 1) and the first attempt's threshold (+0x14 -> word 0). */
void jpeg_prepare_output_bound(unsigned int request, unsigned int capacity)
{
    volatile unsigned int *words = (volatile unsigned int *)request;
    unsigned int target;
    if (!capacity) return;
    words[XPP_JPEG_CAPACITY_OFFSET / 4] = capacity;
    words[XPP_JPEG_BOUND_OFFSET / 4] = capacity;
    target = jpeg_output_retry_target(capacity);
    *(volatile unsigned int *)(words[0x10 / 4] + 4) = target;
    *(volatile unsigned int *)words[0x14 / 4] = jpeg_output_retry_threshold(target);
}
