/* lib/luts catalog: the LUTs on the card under FUJIMOD\LUTS.
 *
 * Layout: files directly in FUJIMOD\LUTS and one level of group folders
 * (FUJIMOD\LUTS\<GROUP>\...). Card I/O sees 8.3 names only, so a LUT's
 * identity is its folder and 8.3 stem ("PRINT\K2383"); its display name comes
 * from inside the files.
 *
 * Entry kinds, by stem within one folder:
 *   <STEM>.JSN + <STEM>.LUT   a prepared LUT for the DR100 base: a card film
 *                             recipe and its 17^3 companion table (the
 *                             FUJIMOD\FILMS formats), built from the .cube by
 *                             host preparation or the camera converter;
 *   <STEM>.JS4 + <STEM>.LU4   optional, the same for the DR400 base;
 *   <STEM>.CUB                the original .cube (8.3 alias of *.cube).
 * Hardware mode needs only the validated .JSN or .JS4 recipe.
 * A stem with a prepared base is selectable (with or without its .CUB). A .CUB
 * without a prepared base is listed as LUT_NOT_PREPARED when its input is known. Broken files are listed with their reason.
 *
 * Order: files directly in LUTS first (group ""), then groups by folder name;
 * within a group by display name. The catalog never blocks: it scans on its
 * own schedule (REC idle, like the card film loader) and publishes a new
 * generation when the contents change. All functions run on the UI task. */
#ifndef LUT_CATALOG_H
#define LUT_CATALOG_H

#define LUT_CATALOG_CAPACITY 64
#define LUT_PATH_BYTES 20     /* "GROUP123\STEM1234" + NUL */
#define LUT_GROUP_BYTES 9
#define LUT_NAME_BYTES 40
#define LUT_SHORT_BYTES 7     /* the ACROS-style column label, <= 6 characters */
#define LUT_DESCRIPTION_BYTES 96

enum lut_input { LUT_INPUT_UNKNOWN, LUT_INPUT_FLOG, LUT_INPUT_LOGC3, LUT_INPUT_REC709 };

enum lut_status {
    LUT_READY,              /* selectable */
    LUT_NOT_PREPARED,       /* .CUB only: needs conversion */
    LUT_INPUT_NEEDED,       /* .CUB with unknown input space (set in INFO/EDIT) */
    LUT_BROKEN_1D,          /* LUT_1D_SIZE: not supported */
    LUT_BROKEN_SIZE,        /* LUT_3D_SIZE above 65 */
    LUT_BROKEN_UNREADABLE,  /* no size line, bad pair, bad JSN/LUT checksums */
};

enum { LUT_BASE_DR100 = 1, LUT_BASE_DR400 = 2 };

enum lut_catalog_state { LUT_CATALOG_LOADING, LUT_CATALOG_READY, LUT_CATALOG_NO_CARD };

struct lut_entry {
    char path[LUT_PATH_BYTES];              /* identity, saved in settings and C1-C7 */
    char group[LUT_GROUP_BYTES];            /* folder name, "" directly in LUTS */
    char name[LUT_NAME_BYTES];              /* JSN "name", else .CUB TITLE, else stem */
    char short_name[LUT_SHORT_BYTES];       /* JSN "short", else derived (see catalog README) */
    char description[LUT_DESCRIPTION_BYTES];/* JSN "description", else "" */
    unsigned char input;                    /* enum lut_input in effect (override, else detected) */
    unsigned char input_detected;           /* enum lut_input from the files, before overrides */
    unsigned char status;                   /* enum lut_status */
    unsigned char edge;                     /* .CUB LUT_3D_SIZE (17, 33, 65...), 0 if unknown */
    unsigned char prepared;                 /* a valid prepared base is present */
    unsigned char bases;                    /* LUT_BASE_* bits of the valid bases */
};

enum lut_catalog_state lut_catalog_state(void);
unsigned int lut_catalog_generation(void);  /* changes whenever entries change */
unsigned int lut_catalog_count(void);
const struct lut_entry *lut_catalog_entry(unsigned int index);   /* NULL past the end */
int lut_catalog_find(const char *path);                          /* index, or -1 */
/* Override the input space of entry `index` (LUT_INPUT_UNKNOWN clears the
 * override). Saved in FUJIMOD/SETTINGS.JSN through lib/settings; 0 on success. */
int lut_catalog_set_input(unsigned int index, enum lut_input input);
void lut_catalog_rescan(void);                                    /* e.g. after a card change */

#endif
