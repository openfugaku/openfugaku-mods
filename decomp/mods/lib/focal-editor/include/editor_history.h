/* Target-independent undo steps and variants of the RAW editor. */
#ifndef FM_FOCAL_EDITOR_HISTORY_H
#define FM_FOCAL_EDITOR_HISTORY_H

#include "editor_advanced.h"
#include "editor_grade.h"
#include "editor_crop.h"
#include "fm_raw_develop.h"
#include <stdint.h>

enum {
    FM_ED_UNDO_CAP = 24,
    FM_ED_VARIANT_COUNT = 4,
};

/* Everything an edit can change. */
struct FM_EditorSnapshot {
    struct FM_RawDevelopParams params;
    uint16_t base_film;             /* FILM's choice, kept while a LUT is the film that develops */
    struct FM_EditorCrop crop;
    struct FM_EditorAdvanced advanced;
    struct FM_EditorGrade grade;
    struct FM_RawEffects effects;
    /* What a recipe names and this card lacks: the edit develops without it but still saves it.
     * Choosing a film or LUT ends it. */
    uint16_t lost_film;             /* its identity; 0: none */
    uint8_t lost_lut;               /* its LUT kind in a recipe; 0: none */
    uint32_t lost_lut_hash;
};

struct FM_EditorVariant {
    struct FM_EditorSnapshot steps[FM_ED_UNDO_CAP];
    uint8_t count, cursor;          /* 0 steps: the variant is not used */
};

struct FM_EditorHistory {
    struct FM_EditorVariant variant[FM_ED_VARIANT_COUNT];
    uint8_t active;
};

int FM_EditorSnapshot_equal(const struct FM_EditorSnapshot *a, const struct FM_EditorSnapshot *b);
/* One variant with one step. */
void FM_EditorHistory_init(struct FM_EditorHistory *h, const struct FM_EditorSnapshot *initial);
/* The active variant's current step. */
const struct FM_EditorSnapshot *FM_EditorHistory_current(const struct FM_EditorHistory *h, unsigned int index);
unsigned int FM_EditorHistory_used(const struct FM_EditorHistory *h);
/* A step that equals the current one is not recorded; a new one drops the steps ahead. */
void FM_EditorHistory_push(struct FM_EditorHistory *h, const struct FM_EditorSnapshot *snap);
unsigned int FM_EditorHistory_undoSteps(const struct FM_EditorHistory *h);
unsigned int FM_EditorHistory_redoSteps(const struct FM_EditorHistory *h);
int FM_EditorHistory_undo(struct FM_EditorHistory *h, struct FM_EditorSnapshot *out);
int FM_EditorHistory_redo(struct FM_EditorHistory *h, struct FM_EditorSnapshot *out);
/* Returns 0 for a variant that is not used. */
int FM_EditorHistory_select(struct FM_EditorHistory *h, unsigned int index, struct FM_EditorSnapshot *out);
/* A free variant that starts from the current step, with nothing to undo. Returns 0 when all are used. */
int FM_EditorHistory_clone(struct FM_EditorHistory *h);
/* A new variant that starts from `from` (the photo as shot); 0 when all are used. */
int FM_EditorHistory_cloneFrom(struct FM_EditorHistory *h, const struct FM_EditorSnapshot *from);

#endif
