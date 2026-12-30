/* Versioned handoff from EXR II stage 2 to a release's stage 3. */
#ifndef FM_STAGE3_HANDOFF_H
#define FM_STAGE3_HANDOFF_H

#define FM_STAGE3_INTERFACE_VERSION 2u

struct fm_stage3_handoff {
    unsigned int version;
    unsigned int size;
    const char *firmware;
    const char *manifest;
    unsigned int manifest_length;
    unsigned int gen;
    unsigned int slot;
    unsigned int chained;
    /* The SD card stage 2 left selected in Transfer state, on the clock it
     * chose (lib/sd-host/exr2 FM_SDHost_resume). */
    unsigned int sd_rca;
    unsigned int sd_sector_count;
};

/* Stage 3 is loaded at FM_STAGE3_BASE and entered with a pointer to this
 * structure. Its return value is ignored; when it returns, stage 2 returns
 * to the NAND bootloader and stock stage 1 resumes. */
typedef int (*fm_stage3_entry)(const struct fm_stage3_handoff *handoff);

#endif
