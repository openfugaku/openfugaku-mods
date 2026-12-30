#ifndef FM_CUSTOM_EXTRA_RECORDS_H
#define FM_CUSTOM_EXTRA_RECORDS_H

#include "fm_custom_slots.h"

#define FM_CUSTOM_EXTRA_BANKS 7
#define FM_CUSTOM_EXTRA_LEGACY_LIMIT 20
/* Whether the library imports FUJIMOD/CSLOTS.BIN, the records an earlier mod build kept for the X70 and
 * X-T3. A body that never had that file sets 0 and keeps neither the read buffer nor the import copy. */
#ifndef FM_CUSTOM_EXTRA_LEGACY_IMPORT
#define FM_CUSTOM_EXTRA_LEGACY_IMPORT 1
#endif
/* Records one bank holds, registered values and unknown keys together. A body whose data region is tight
 * declares a smaller one (X-T4 2.12: 20); a SETTINGS.JSN bank with more is refused whole (decode returns -22). */
#ifndef FM_CUSTOM_EXTRA_RECORD_LIMIT
#define FM_CUSTOM_EXTRA_RECORD_LIMIT 40
#endif
#define FM_CUSTOM_EXTRA_LEGACY_BYTES (8 + FM_CUSTOM_EXTRA_BANKS * FM_CUSTOM_EXTRA_LEGACY_LIMIT * 8)

struct FM_CustomExtraRecord {
    uint32_t hash;
    int32_t value;
    FM_CustomSlotStamp stamp;
};

struct FM_CustomExtraBank {
    unsigned int count;
    struct FM_CustomExtraRecord records[FM_CUSTOM_EXTRA_RECORD_LIMIT];
};

struct FM_CustomExtraDocument {
    bool imported;
    struct FM_CustomExtraBank banks[FM_CUSTOM_EXTRA_BANKS];
};

struct FM_CustomExtraStage {
    FM_CustomSlotIdentity identity;
    FM_CustomSlotBank bank;
    struct FM_CustomExtraBank snapshot;
};

bool FM_CustomExtraPut(struct FM_CustomExtraBank *, struct FM_CustomExtraRecord);
const struct FM_CustomExtraRecord *FM_CustomExtraFind(const struct FM_CustomExtraBank *, uint32_t);
void FM_CustomExtraStage(struct FM_CustomExtraStage *, FM_CustomSlotIdentity, FM_CustomSlotBank,
    const struct FM_CustomExtraBank *);
bool FM_CustomExtraFinish(struct FM_CustomExtraStage *, FM_CustomSlotIdentity, enum FM_CustomSlotNative,
    FM_CustomSlotStamp, struct FM_CustomExtraDocument *, struct FM_CustomExtraDocument *edits);
bool FM_CustomExtraMatches(const struct FM_CustomExtraRecord *, FM_CustomSlotStamp);
bool FM_CustomExtraAssociate(struct FM_CustomExtraBank *, struct FM_CustomExtraBank *, uint32_t,
    FM_CustomSlotStamp native, FM_CustomSlotStamp verified);
bool FM_CustomExtraOverlay(struct FM_CustomExtraDocument *, const struct FM_CustomExtraDocument *);
bool FM_CustomExtraImport(const void *, size_t, struct FM_CustomExtraDocument *);

struct x70_json_writer;
int FM_CustomExtraDecode(const char *, int, struct FM_CustomExtraDocument *);
int FM_CustomExtraEncode(const struct FM_CustomExtraDocument *, struct x70_json_writer *);

#endif
