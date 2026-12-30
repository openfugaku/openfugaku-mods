/* Internal interfaces of lib/luts/xpp/catalog. */
#ifndef FM_LUT_CATALOG_INTERNAL_H
#define FM_LUT_CATALOG_INTERNAL_H

#include "../../include/lut_catalog.h"
#include "fm_card_film_lut.h"   /* FM_CARD_FILM_LUT_NODES/BYTES (lib/films) */

enum lut_file_kind {
    LUT_FILE_OTHER, LUT_FILE_JSN, LUT_FILE_LUT, LUT_FILE_JS4, LUT_FILE_LU4, LUT_FILE_CUB
};

/* ---- names.c ---- */
int FM_Lut_same_text(const char *a, const char *b);      /* ASCII case-folded */
int FM_Lut_fold_compare(const char *a, const char *b);
void FM_Lut_copy(char *out, int capacity, const char *text);
void FM_Lut_upper(char *text);
int FM_Lut_file_kind(const char *name);
int FM_Lut_stem(char *out, int capacity, const char *name);
void FM_Lut_short_from_name(char *out, int capacity, const char *name);
void FM_Lut_unique_shorts(struct lut_entry *group, unsigned int count);
int FM_Lut_compare(const struct lut_entry *a, const struct lut_entry *b);
int FM_Lut_input_from_text(const char *text);            /* enum lut_input, or -1 */

/* ---- cube.c ---- */
struct FM_LutCube {
    int one_d, have_size, size, title_set;
    unsigned char input;
    char title[LUT_NAME_BYTES];
};
void FM_LutCube_read(struct FM_LutCube *cube, const char *text, int length);

/* ---- jsn.c ---- */
/* The prepared recipe's still mode: the film schema's "mode" member, absent
 * meaning residual. A name outside the three is LUT_MODE_UNKNOWN and makes
 * the document unreadable (the engine's codec refuses it too). */
enum lut_document_mode {
    LUT_MODE_RESIDUAL, LUT_MODE_STILL_N, LUT_MODE_HARDWARE, LUT_MODE_UNKNOWN
};

struct FM_LutJsn {
    char name[LUT_NAME_BYTES];
    char short_name[LUT_SHORT_BYTES];
    char description[LUT_DESCRIPTION_BYTES];
    unsigned char input;
    unsigned char mode;                     /* enum lut_document_mode */
    unsigned char has_name, has_short, has_description, has_input;
};
/* Reads the four catalog fields and removes the "short" and "input" members
 * from `text` (in place). Also validates the rest as a prepared film
 * document: strict JSON, balanced, only the film schema's members at the top
 * level, its string members of type string, no duplicates, a known "mode",
 * a well-formed "live" fit, and for the still-n and hardware modes the
 * engine's channel-curve rules (nine native width exponents, 28 rising u14
 * points, a nine-entry matrix when the curves are used). Returns the new
 * length, or negative when the document is malformed; `jsn->mode` is
 * LUT_MODE_UNKNOWN when only the mode name was wrong. */
int FM_LutJsn_read(char *text, int length, struct FM_LutJsn *jsn);

/* ---- settings.c ---- */
int FM_Lut_inputs_override(const char *path);            /* enum lut_input, 0 when unset */
int FM_Lut_inputs_set(const char *path, unsigned char input);   /* 0 on success */
void FM_Lut_inputs_changed(void);                        /* re-apply stored overrides */

/* ---- catalog.c ---- */

/* Published state for the native test and the bug report. The functions
 * below are the interface; these words are read-only diagnostics. */
extern struct lut_entry lut_catalog_entries[LUT_CATALOG_CAPACITY];
struct lut_catalog_published {
    unsigned int generation, count;
    int state;
    /* Scan diagnostics: listings finished, entries seen, group folders found
     * and entries in them, errors. */
    unsigned int listings, listed, groups, group_listed, errors;
    unsigned int entries_address;   /* where the code writes the entries array */
    unsigned int scan_state;        /* the scan step, for diagnostics */
    /* One FNV-1a over each published entry's bytes, for the native test and
     * bug reports: the array itself is read through the accessors. */
    unsigned int fingerprint[LUT_CATALOG_CAPACITY];
};
extern struct lut_catalog_published lut_catalog_published;

void FM_LutCatalog_begin(void);                          /* hide the published set (LOADING) */
struct lut_entry *FM_LutCatalog_stage(void);             /* room for one new entry, else NULL */
void FM_LutCatalog_commit(unsigned int count, int card_ready);
void FM_LutCatalog_unavailable(void);                    /* no card: publish NO_CARD */
unsigned int FM_LutCatalog_fingerprint(unsigned int index);
unsigned int FM_LutCatalog_staged(void);

/* ---- scan.c ---- */
void FM_LutScan_run(void);                               /* one scheduled run */
void FM_LutScan_boot(void);                              /* scan_boot.c: starts the scan once */
void FM_LutScan_rescan(void);                          /* e.g. after a card change */

#endif
