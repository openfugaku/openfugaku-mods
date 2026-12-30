/* Read-only X-Processor Pro optics for the hyperfocal distance. */
#include "fm_hyperfocal_xpp.h"

#include <stddef.h>

/* These layouts describe fields in runtime objects reached through the
 * firmware's named pointer slots. They contain no fixed RAM addresses. The
 * offsets are the X-T20's unless the target header names its own (the X-T2's
 * records are 0x316 and 0xb56f). */
#ifndef XPP_OSD_RECORD_F_NUMBER
#define XPP_OSD_RECORD_F_NUMBER 0x1da
#endif
#ifndef XPP_LENS_EXECUTION_BO
#define XPP_LENS_EXECUTION_BO 0x83f1
#endif
struct hyperfocal_osd_record_layout {
    volatile unsigned int flags;
    unsigned char reserved[XPP_OSD_RECORD_F_NUMBER - sizeof(unsigned int)];
    volatile unsigned short f_number_100;
};

struct hyperfocal_lens_execution_layout {
    unsigned char reserved[XPP_LENS_EXECUTION_BO];
    volatile unsigned char bo_lens_execution;
};

_Static_assert(offsetof(struct hyperfocal_osd_record_layout, f_number_100) == XPP_OSD_RECORD_F_NUMBER,
    "aperture field offset");
_Static_assert(offsetof(struct hyperfocal_lens_execution_layout, bo_lens_execution) == XPP_LENS_EXECUTION_BO,
    "lens execution field offset");

extern volatile unsigned char ui_mode;
extern volatile unsigned int * volatile osd_record_state;
extern volatile unsigned char * volatile osd_lens_execution_snapshot;
extern volatile unsigned short lens_focal_length_raw;
extern volatile unsigned char osd_aperture_label_blocked;
extern volatile unsigned char info_bo_lens_execution;
extern volatile unsigned char info_lens_errors[4];

int FM_hyperfocalReadOptics(struct FM_hyperfocal_optics *optics)
{
    volatile unsigned int *record = osd_record_state;
    volatile unsigned char *lens_snapshot = osd_lens_execution_snapshot;
    const volatile struct hyperfocal_osd_record_layout *record_layout;
    const volatile struct hyperfocal_lens_execution_layout *lens_layout;

    if (!record || !lens_snapshot || ui_mode != 3) return 0;
    record_layout = (const volatile struct hyperfocal_osd_record_layout *)record;
    lens_layout = (const volatile struct hyperfocal_lens_execution_layout *)lens_snapshot;
    if (record_layout->flags & 3u) return 0;

    optics->record = record;
    optics->lens_snapshot = lens_snapshot;
    optics->f_number_100 = record_layout->f_number_100;
    optics->focal_tenths = lens_focal_length_raw;
    optics->aperture_blocked = osd_aperture_label_blocked;
    optics->snapshot_lens_execution = lens_layout->bo_lens_execution;
    optics->live_lens_execution = info_bo_lens_execution;
    for (unsigned int i = 0; i < 4; ++i) optics->lens_errors[i] = info_lens_errors[i];

    /* Reject a pointer replacement or a transition into the native blocked
     * state while reading the pointed-to fields. */
    if (record != osd_record_state || lens_snapshot != osd_lens_execution_snapshot ||
        (record_layout->flags & 3u) || ui_mode != 3) return 0;
    return 1;
}

int FM_hyperfocalOpticsValid(const struct FM_hyperfocal_optics *optics)
{
    if (!optics->record || !optics->lens_snapshot ||
        !optics->focal_tenths || optics->focal_tenths >= 65535 ||
        !optics->f_number_100 || optics->f_number_100 >= 65535 ||
        optics->aperture_blocked != 0 ||
        optics->snapshot_lens_execution != 1 || optics->live_lens_execution != 1)
        return 0;
    for (unsigned int i = 0; i < 4; ++i)
        if (optics->lens_errors[i]) return 0;
    return 1;
}

int FM_hyperfocalSameOptics(const struct FM_hyperfocal_optics *a,
                            const struct FM_hyperfocal_optics *b)
{
    if (a->record != b->record || a->lens_snapshot != b->lens_snapshot ||
        a->focal_tenths != b->focal_tenths || a->f_number_100 != b->f_number_100 ||
        a->aperture_blocked != b->aperture_blocked ||
        a->snapshot_lens_execution != b->snapshot_lens_execution ||
        a->live_lens_execution != b->live_lens_execution) return 0;
    for (unsigned int i = 0; i < 4; ++i)
        if (a->lens_errors[i] != b->lens_errors[i]) return 0;
    return 1;
}
