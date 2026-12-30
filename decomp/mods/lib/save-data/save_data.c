/* One settings section for the SAVE DATA SET-UP rows; each mod reads only
 * its own value. Date folders default to off; the card name to the
 * selection's FM_SAVE_DATA_DATE_CARD_NAME_DEFAULT. */
#ifndef A7_CARD_TARGET
#include "api.h"
#endif
#include "x70mod.h"
#include "x70_save_data.h"
#include "../settings/generated/save_data.h"

X70_SHARED volatile int save_data_date_folders;
X70_SHARED volatile int save_data_date_card_name = FM_SAVE_DATA_DATE_CARD_NAME_DEFAULT;
X70_SHARED volatile int save_data_raw_crop_file = 1;
X70_SHARED volatile int FM_recAutoSend = 1;
static char save_data_buffer[128];
/* Menu callbacks publish a complete pending value, so a decode that overlaps
 * the menu's preceding store can replay it. The request generation discards
 * edits whose save completed or failed, including removal of that SD card. */
X70_SHARED static volatile struct {
    unsigned int generation;
    unsigned int value;
} pending_values[4];
X70_SHARED static volatile unsigned int publication;

/* __sync builtins: every camera compiler that builds this library supports
 * them, including GCC 4.6. Each one is a full barrier. */
static unsigned int published(void)
{
    unsigned int value;
    __sync_synchronize();
    value = publication;
    __sync_synchronize();
    return value;
}

static void changed(unsigned int field, volatile int *destination, int value)
{
    __sync_fetch_and_add(&publication, 1u);
    pending_values[field].generation = save_data_settings.requested + 1u;
    pending_values[field].value = !!value;
    *destination = value;
    __sync_fetch_and_add(&publication, 1u);
}

void FM_saveData_dateFoldersChanged(int value)
{
    changed(0, &save_data_date_folders, value);
}

void FM_saveData_dateCardNameChanged(int value)
{
    changed(1, &save_data_date_card_name, value);
}

void FM_saveData_rawCropFileChanged(int value)
{
    changed(2, &save_data_raw_crop_file, value);
}

void FM_saveData_recAutoSendChanged(int value)
{
    changed(3, &FM_recAutoSend, value);
}

static int pending(unsigned int field)
{
    unsigned int generation = pending_values[field].generation;
    return generation > save_data_settings.completed &&
           generation > save_data_settings.failed;
}

static int save_data_decode(const char *text, int length)
{
    settings_save_data_t next;
    unsigned int before;
    if (json_parse_settings_save_data_with_len(text, length, &next)) return -22;
    before = published();
    if (before & 1u) return -16;
    if (pending(0)) next.date_folders = pending_values[0].value;
    if (pending(1)) next.date_card_name = pending_values[1].value;
    if (pending(2)) next.raw_crop_file = pending_values[2].value;
    if (pending(3)) next.rec_auto_send = pending_values[3].value;
    save_data_date_folders = next.date_folders;
    save_data_date_card_name = next.date_card_name;
    save_data_raw_crop_file = next.raw_crop_file;
    FM_recAutoSend = next.rec_auto_send;
    /* A callback that overlapped these stores supplied a newer value. Keep
     * the owner unloaded and retry from its retained values on the next run. */
    return published() == before ? 1 : -16;
}

static int save_data_encode(struct x70_json_writer *writer)
{
    settings_save_data_t current;
    current.date_folders = !!save_data_date_folders;
    current.date_card_name = !!save_data_date_card_name;
    current.raw_crop_file = !!save_data_raw_crop_file;
    current.rec_auto_send = !!FM_recAutoSend;
    return json_emit_settings_save_data(&current, 0, writer);
}

FM_NATIVE_SETTINGS_SECTION(save_data_settings, WHEN_READY, "save_data",
                           save_data_decode, save_data_encode,
                           save_data_buffer, sizeof save_data_buffer, 0, .merge_pending=save_data_decode);
