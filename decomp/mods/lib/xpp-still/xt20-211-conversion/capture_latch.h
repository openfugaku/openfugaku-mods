#pragma once
/* Which capture records hold a photo whose look is not latched yet.
 * Stock reuses a record, with the same frame number, for later photos, so
 * neither tells two photos apart. It builds one still profile per developed
 * frame before it writes that frame's metadata: the build marks the record,
 * and the first metadata write of the photo takes the mark. Stock can develop
 * another record before it encodes the preceding one, hence several marks. */
struct FM_CaptureMarks {
    const unsigned char *record[8];
};

static inline void FM_CaptureMarks_developed(struct FM_CaptureMarks *marks, const unsigned char *record)
{
    enum { COUNT = sizeof marks->record / sizeof marks->record[0] };
    if (!record) return;
    for (unsigned int i = 0; i < COUNT; ++i)
        if (__atomic_load_n(&marks->record[i], __ATOMIC_ACQUIRE) == record) return;
    for (unsigned int i = 0; i < COUNT; ++i) {
        const unsigned char *empty = 0;
        if (__atomic_compare_exchange_n(&marks->record[i], &empty, record, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    }
    /* Every mark belongs to a frame that never wrote metadata. */
    __atomic_store_n(&marks->record[0], record, __ATOMIC_RELEASE);
}

/* 1 once per developed photo. */
static inline int FM_CaptureMarks_take(struct FM_CaptureMarks *marks, const unsigned char *record)
{
    for (unsigned int i = 0; record && i < sizeof marks->record / sizeof marks->record[0]; ++i) {
        const unsigned char *marked = record;
        if (__atomic_compare_exchange_n(&marks->record[i], &marked, (const unsigned char *)0, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return 1;
    }
    return 0;
}
