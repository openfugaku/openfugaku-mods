/* Target-independent async RAW development state machine and parameter model. */
#ifndef FM_RAW_DEVELOP_H
#define FM_RAW_DEVELOP_H

#include <stdint.h>
#include "fm_raw_effects.h"
#include "fm_raw_crop.h"

void FM_RawDevelop_setCrop(const struct FM_RawDevelopCrop *crop); /* NULL clears */

/* Straighten (rotation) of the next RAW developments, in half-degrees
 * (the editor's -30..+30 = -15.0..+15.0 degrees); 0 clears. Positive
 * rotates the picture clockwise as viewed. Read once per conversion. */
void FM_RawDevelop_setStraighten(int half_degrees);

/* Turn of the next RAW developments: left-right mirror of the photo as it is
 * viewed (after its own Exif orientation), then quarter_turns_clockwise
 * clockwise as viewed (0..3); (0, 0) clears. Read once per conversion. */
void FM_RawDevelop_setTurn(unsigned int quarter_turns_clockwise, int mirror);

/* Pixel size and JPEG quality of the next saved RAW development: size 0=L,
 * 1=M, 2=S (stock's 3:2 pixel sizes), quality 0=FINE, 1=NORMAL. (0,0) or never
 * called leaves stock untouched. Applies to saves only, never to a draft
 * preview; a crop request applies to the resized picture. */
void FM_RawDevelop_setOutput(unsigned int size, unsigned int quality);

/* The photo's own as-shot WB gain triplet sentinel for asShotKelvin. */
#define FM_RAWDEV_WB_AS_SHOT 0xffu

/* Nearest model K index (0..30, KELVIN_STEPS order) and editor WB SHIFT
 * (-9..+9) matching the stock record's gains for one WB picker key (0=AUTO,
 * 1..7/9..11 presets/custom, 8=KELVIN) or FM_RAWDEV_WB_AS_SHOT. Returns 0
 * while the needed stock record triplet is not available. */
int FM_RawDevelop_asShotKelvin(unsigned int wb_key, uint8_t *kelvin_index,
                               int8_t *shift_r, int8_t *shift_b);

/* Stock RAW CONVERSION parameter picker keys + mod-carried still effects.
 * All stock fields store picker keys (as accepted by raw_film_apply and
 * returned by setp_effective_get) so the editor never has to duplicate
 * firmware code-table translations or shared-byte packing. */
struct FM_RawDevelopParams {
    uint8_t push_pull;          /* 0x344: 0..15 (-2 EV .. +3 EV in 1/3 stops, 6 = 0) */
    uint8_t dynamic_range;      /* 0x345: 0=100%, 1=200%, 2=400% */
    uint16_t film;              /* 0x346: stock 0..14, or added/card film key */
    uint8_t grain;              /* 0x347: 0=STRONG, 1=WEAK, 2=OFF (native) */
    uint8_t wb;                 /* 0x348: stock WB mode picker key */
    uint8_t wb_kelvin;          /* 0x349: 0..30 (2500K..10000K) */
    int8_t wb_shift_r;          /* 0x34b: -9..+9 */
    int8_t wb_shift_b;          /* 0x34c: -9..+9 */
    uint8_t color;              /* 0x34d: 0..8 (+4..-4 picker key, 4 = 0) */
    uint8_t sharpness;          /* 0x34e: 0..8 (+4..-4 picker key, 4 = 0) */
    uint8_t nr;                 /* 0x34f: 0..8 (+4..-4 picker key, 4 = 0) */
    uint8_t highlight;          /* 0x350: 0..6 (+4..-2 picker key, 4 = 0) */
    uint8_t shadow;             /* 0x351: 0..6 (+4..-2 picker key, 4 = 0) */
    uint8_t lmo;                /* 0x352: 0=OFF, 1=ON */
    uint8_t color_space;        /* 0x353: 0=sRGB, 1=Adobe RGB */

    /* Mod-carried effects (FM_RawField in fm_raw_fields.h). */
    uint8_t clarity;            /* 0..10 (-5..+5, 5 = 0) */
    uint8_t color_chrome;       /* 0=OFF, 1=WEAK, 2=STRONG */
    uint8_t color_chrome_blue;  /* 0=OFF, 1=WEAK, 2=STRONG */
    uint8_t highlight_half;     /* 0 = use native, 1..13 = -2..+4 in 0.5 steps */
    uint8_t shadow_half;        /* 0 = use native, 1..13 = -2..+4 in 0.5 steps */
    uint8_t smooth_skin;        /* 0=OFF, 1=WEAK, 2=STRONG */
    uint8_t lut_amount;         /* LUT opacity 10..100 percent; 0 reads as 100 */
};

/* The as-shot film of a photo developed with a LUT. It has no picker key: the
 * target puts the photo's own LUT back when this value is applied. */
#define FM_RAWDEV_FILM_LUT 0xfffeu

/* Card LUT keys in the editor's film list: FM_RAWDEV_FILM_LUT_FIRST + catalog index.
 * They sit in the gap below FM_RAWDEV_FILM_LUT and use PROVIA as the stock film. */
#define FM_RAWDEV_FILM_LUT_FIRST 0xf000u
static inline int FM_RawDevelop_isLutKey(unsigned int film)
{
    return film >= FM_RAWDEV_FILM_LUT_FIRST && film < FM_RAWDEV_FILM_LUT;
}
/* Film identity/key conversions: LUT keys pass through; other keys use the target's mapping. */
static inline unsigned int FM_RawDevelop_filmIdentity(unsigned int key, unsigned int (*convert)(unsigned int))
{
    if (FM_RawDevelop_isLutKey(key)) return key;
    return convert ? convert(key) : key;
}
static inline unsigned int FM_RawDevelop_filmKey(unsigned int identity, unsigned int (*convert)(unsigned int))
{
    if (FM_RawDevelop_isLutKey(identity)) return identity;
    return identity < 15u || !convert ? identity : convert(identity);
}

enum FM_RawDevelopPhase {
    FM_RAWDEV_IDLE = 0,
    FM_RAWDEV_OPENING,          /* waiting for stock RAW CONVERSION list screen */
    FM_RAWDEV_READY,            /* on RAW list screen, synced and idle */
    FM_RAWDEV_PREVIEW_BACK,     /* on preview screen, posting BACK to return to list */
    FM_RAWDEV_PREVIEW_SUBMIT,   /* on list screen, applying params + posting Q */
    FM_RAWDEV_DEVELOPING,       /* processing/developing, waiting for preview screen */
    FM_RAWDEV_PREVIEW_READY,    /* on preview screen showing developed image */
    FM_RAWDEV_CREATING,         /* posting OK on preview screen to save JPEG */
    FM_RAWDEV_CREATED,          /* JPEG saved, returned from preview */
    FM_RAWDEV_CLOSING,          /* unwinding stock RAW screens back to frame screen */
    FM_RAWDEV_FAILED,           /* timed out or aborted */
};

enum FM_RawDevelopKey {
    FM_RAWDEV_KEY_NONE = 0,
    FM_RAWDEV_KEY_Q,
    FM_RAWDEV_KEY_OK,
    FM_RAWDEV_KEY_BACK,
};

enum FM_RawDevelopScreen {
    FM_RAWDEV_SCREEN_OTHER = 0,
    FM_RAWDEV_SCREEN_FRAME,
    FM_RAWDEV_SCREEN_RAW_LIST,
    FM_RAWDEV_SCREEN_PROCESSING,
    FM_RAWDEV_SCREEN_PREVIEW,
    FM_RAWDEV_SCREEN_MENU,      /* stock's PLAYBACK MENU, behind the RAW list */
};

enum FM_RawDevelopDirect {
    FM_RAWDEV_DIRECT_BUSY = 0,  /* stock is not at rest yet: nothing posted */
    FM_RAWDEV_DIRECT_LEAVING,   /* stock leaves the finished preview: a development has to follow */
    FM_RAWDEV_DIRECT_STARTED,
};

struct FM_RawDevelopOps {
    void *context;
    void (*press_key)(void *context, enum FM_RawDevelopKey key);
    void (*release_key)(void *context, enum FM_RawDevelopKey key);
    void (*read_params)(void *context, struct FM_RawDevelopParams *out);
    void (*apply_params)(void *context, const struct FM_RawDevelopParams *desired,
                         const struct FM_RawDevelopParams *applied);
    /* 1: applied params are ready for stock Q; 0: still preparing; -1: unavailable.
     * NULL means ready. Called after apply_params, before Q. */
    int (*ready_to_develop)(void *context, const struct FM_RawDevelopParams *applied);
    /* Replace unavailable applied params with the fallback development (PROVIA). */
    void (*fallback_params)(void *context, struct FM_RawDevelopParams *params);
    void (*revert_as_shot)(void *context);
    /* Called just before Q: 1 develops a preview only, which the target may
     * render at a reduced size; 0 develops the JPEG to save. NULL: every
     * development is full size and a preview can be saved as it is. */
    void (*set_draft)(void *context, int draft);
    void (*on_changed)(void *context, enum FM_RawDevelopPhase phase);
    /* Nonzero when the caller still holds the picture of these values and
     * shows it: no preview is developed for them. A JPEG always develops.
     * NULL: none is held. */
    int (*picture_held)(void *context, const struct FM_RawDevelopParams *params, uint64_t tools_key);
    /* Develop the applied values again while stock stays on its preview screen,
     * without keys. Called every step: it takes stock out of the finished
     * preview and starts as soon as stock can. develop_done then tells when the
     * picture is out. NULL: BACK to the list, then Q. */
    enum FM_RawDevelopDirect (*develop_direct)(void *context);
    int (*develop_done)(void *context);
    /* Nonzero when stock takes OK or BACK on its preview screen; it drops a key
     * that comes while it still works on the picture. NULL: always. */
    int (*preview_rests)(void *context);
};

struct FM_RawDevelop {
    struct FM_RawDevelopOps ops;
    enum FM_RawDevelopPhase phase;
    struct FM_RawDevelopParams as_shot;
    struct FM_RawDevelopParams desired;
    struct FM_RawDevelopParams applied;
    /* Caller effects outside the parameter picker (the editor's film tools):
     * an opaque key, 0 for neutral/absent. A different desired key marks the
     * development dirty and latches as applied with the parameters. */
    uint64_t tools_key;
    uint64_t applied_tools_key;
    uint32_t phase_at_ms;
    uint32_t key_at_ms;
    uint32_t release_at_ms;
    enum FM_RawDevelopKey held_key;
    uint8_t dirty;              /* desired != applied */
    uint8_t want_preview;       /* preview requested (coalesces rapid edits) */
    uint8_t want_create;        /* save JPEG requested */
    uint8_t want_revert;        /* revert to as-shot pending */
    uint8_t auto_preview;       /* auto-trigger preview when params change */
    uint8_t created_any;        /* at least one JPEG was created this session */
    uint8_t preview_valid;      /* preview screen matches applied */
    uint8_t preview_draft;      /* that preview was a draft: saving develops again */
    uint8_t want_full;          /* develop the shown values again with full-size passes (zoom) */
    uint8_t preview_full;       /* that preview ran its passes at full size */
    uint32_t preview_count;
    uint32_t create_count;
    uint8_t fail_reason;
    uint8_t resume;             /* OPENING again in the same session: keep the edits */
    uint8_t ok_sent;            /* CREATING has posted its one OK */
    uint8_t close_pending;      /* close asked for while stock stores the JPEG */
    uint8_t create_refused;     /* stock went back to the list without storing */
    uint8_t back_pending;       /* BACK posted, the screen has not changed yet */
    uint8_t list_seen;          /* CREATING has seen the list screen */
    uint8_t direct;             /* a develop_direct development is under way */
    uint8_t leaving;            /* develop_direct took stock out of its preview */
    uint8_t waiting_ready;      /* the submission is waiting for ready_to_develop */
    uint8_t params_fallback;    /* the last development used the fallback params */
    uint8_t fallback_reason;    /* 1: unavailable, 2: timeout */
    uint32_t wait_at_ms;
    enum FM_RawDevelopScreen back_screen;
    uint32_t back_at_ms;
    uint32_t list_at_ms;
    uint32_t close_at_ms;
};

/* FILM EFFECTS and the ADVANCED look of the next RAW developments. The values stay the caller's:
 * they are read again before every development. NULL clears. */
struct FM_FilmGrade;
void FM_RawDevelop_setEffects(const struct FM_RawEffects *effects);
void FM_RawDevelop_setLook(const struct FM_FilmGrade *look);

/* The nearest stock picker key of what the photo develops with: its mod-carried
 * half-step tone when it has one, else the stock key itself. */
int FM_RawDevelop_toneKey(unsigned int key, unsigned int half);

int FM_RawDevelop_paramsEqual(const struct FM_RawDevelopParams *a,
                              const struct FM_RawDevelopParams *b);
/* The picture key of a development: FNV-1a over every parameter byte and the tools key; never 0. */
uint64_t FM_RawDevelop_pictureKey(const struct FM_RawDevelopParams *params, uint64_t tools_key);
void FM_RawDevelop_init(struct FM_RawDevelop *rd, const struct FM_RawDevelopOps *ops);
void FM_RawDevelop_open(struct FM_RawDevelop *rd, uint32_t now_ms, int auto_preview);
void FM_RawDevelop_setParams(struct FM_RawDevelop *rd, const struct FM_RawDevelopParams *params);
/* Changes outside FM_RawDevelopParams that alter the development, e.g. the
 * editor's film tools. A key different from the applied one marks the
 * development dirty like a parameter change, so it previews again. */
void FM_RawDevelop_setToolsKey(struct FM_RawDevelop *rd, uint64_t key);
void FM_RawDevelop_requestPreview(struct FM_RawDevelop *rd);
/* Develop the previewed values again with their passes at full size, for a zoomed view; 0 if not now. */
int FM_RawDevelop_requestFull(struct FM_RawDevelop *rd);
void FM_RawDevelop_requestCreate(struct FM_RawDevelop *rd);
void FM_RawDevelop_revertAsShot(struct FM_RawDevelop *rd);
void FM_RawDevelop_close(struct FM_RawDevelop *rd, uint32_t now_ms);
/* A store leaves stock on its frame screen, outside RAW CONVERSION. Nonzero
 * when the session wants another preview or JPEG there: the host takes stock
 * back to the list for the same frame, then calls resume. */
int FM_RawDevelop_needsReopen(const struct FM_RawDevelop *rd);
void FM_RawDevelop_resume(struct FM_RawDevelop *rd, uint32_t now_ms);
/* Give up at once (mode change, exit key): releases a held key, posts no more. */
void FM_RawDevelop_abort(struct FM_RawDevelop *rd, uint32_t now_ms);
void FM_RawDevelop_step(struct FM_RawDevelop *rd, enum FM_RawDevelopScreen screen, uint32_t now_ms);

int FM_RawDevelop_isBusy(const struct FM_RawDevelop *rd);
int FM_RawDevelop_isDirty(const struct FM_RawDevelop *rd);
int FM_RawDevelop_previewMatches(const struct FM_RawDevelop *rd);
/* The caller shows the desired values from a picture it holds (picture_held). */
int FM_RawDevelop_pictureHeld(const struct FM_RawDevelop *rd);
/* Open, and the next step starts nothing on stock's side. Values shown from a held picture stay
 * dirty for as long as they are shown, and rest all the same. */
int FM_RawDevelop_isResting(const struct FM_RawDevelop *rd);

#endif
