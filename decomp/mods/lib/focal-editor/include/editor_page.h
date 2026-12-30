/* The RAW editor's page, phone style: the picture fills the panel (720x480 LCD, 720x540 EVF), one bar
 * along the bottom holds the tools, then the open tool's settings. Settings apply at once. */
#ifndef FM_FOCAL_EDITOR_PAGE_H
#define FM_FOCAL_EDITOR_PAGE_H

#include "editor_photos.h"
#include "editor_values.h"
#include "fm_raw_develop.h"

enum FM_EditorKey {
    FM_ED_KEY_NONE, FM_ED_KEY_UP, FM_ED_KEY_DOWN, FM_ED_KEY_LEFT, FM_ED_KEY_RIGHT, FM_ED_KEY_OK, FM_ED_KEY_BACK,
    FM_ED_KEY_Q,            /* the SAVE sheet, there: save */
    FM_ED_KEY_FN,           /* the screen's second choice */
    FM_ED_KEY_FRONT_LEFT, FM_ED_KEY_FRONT_RIGHT,    /* values */
    FM_ED_KEY_REAR_LEFT, FM_ED_KEY_REAR_RIGHT,      /* zoom */
    FM_ED_KEY_TRASH,        /* undo, held: redo; in a tool: reset */
    FM_ED_KEY_AF_L,         /* held: without the ADVANCED edits */
    FM_ED_KEY_AE_L,         /* A/B */
    FM_ED_KEY_REAR_PRESS,   /* the rear dial pressed: VIEW */
};

/* What the host has to do after a key, a touch or a step. */
enum { FM_ED_ASK_CLOSE = 1, FM_ED_ASK_DISCARD = 2 /* with CLOSE: the edits are dropped */,
       FM_ED_ASK_PHOTO = 4 /* over live view: open the photo in focus with the look in use */,
       FM_ED_ASK_SHOOT = 8 /* with CLOSE, over live view: a recipe was chosen, to live view and not back to the menu */,
       FM_ED_ASK_EDIT_FILM = 16 /* live view: release focal-playback and open ISP film editor for current base film */ };
enum { FM_ED_NAME_NEW = -1, FM_ED_NAME_OWNER = -2, FM_ED_NAME_FILM = -3 };
struct FM_EditorPage;
void FM_EditorPage_recipeRefused(struct FM_EditorPage *page);

/* A layer whose opacity fades after a hold time (no layout). */
struct fader {
    double at;
    uint16_t hold_ms;
    uint8_t start, alive;
    uint16_t layer;
};

/* An eased slide and fade of one layer (position and opacity only). */
struct slide_anim {
    double start_ms;
    float from_x, from_y;
    uint16_t dur_ms;
    uint8_t trigger, running;
    uint8_t solid;              /* slides without fading in */
    uint16_t layer;
    uint32_t layer_id;
};

/* A retained layer that glides from its previous layout x to the new one (position only). */
struct glide {
    double start;
    float x, from, target;  /* target: layout x the frame declared */
    uint32_t ctx, want;
    uint16_t layer;
    uint16_t ms;            /* 0: GLIDE_MS */
    uint8_t running, valid, allow, vertical; /* vertical: glide along y (sidebar rows) */
};

/* APPLY TO GROUP: one batch over the current photo and the other RAW frames of its group. */
enum { FM_ED_BATCH_IDLE, FM_ED_BATCH_PHOTO, FM_ED_BATCH_BETWEEN, FM_ED_BATCH_DONE };
struct FM_EditorBatch {
    uint16_t total, index, saved, failed, saved_mark, refused_mark;
    uint8_t state, stop;
    uint8_t jpeg_size, jpeg_quality, lut_amount;
    struct FM_EditorRecipe recipe;
};

enum { FM_ED_CONFIRM_NONE = 0, FM_ED_CONFIRM_GROUP = 1, FM_ED_CONFIRM_EXIT = 2 };

/* The controls over the picture: in from the screen's edges once the photo is read, out by them at
 * the close. GONE: they left without a motion (a save had already cleared the screen). */
enum { FM_ED_CHROME_NONE, FM_ED_CHROME_IN, FM_ED_CHROME_OUT, FM_ED_CHROME_GONE };
enum { FM_ED_CHROME_MS = 180 };
enum { FM_ED_VEIL_NONE, FM_ED_VEIL_OUT, FM_ED_VEIL_IN, FM_ED_VEIL_MS = 160 };
/* The recipe list: an optional CURRENT SETTINGS row (live view with no active recipe), C1..C7,
 * then the built-in recipes and the card's. An id tells a recipe: a built-in one has
 * 0..FM_ED_PRESETS - 1, the card's item i has FM_ED_PRESETS + i, -1 is none, -2 is current camera. */
enum { FM_ED_ID_NONE = -1, FM_ED_ID_CURRENT = -2, FM_ED_SLOT_NONE = -1, FM_ED_SLOT_CURRENT = -2 };
struct FM_EditorRecipeRow { int8_t slot, id; };     /* slot: 0..6, FM_ED_SLOT_CURRENT, or -1 below them */
enum { FM_ED_LIST_IDS = FM_ED_PRESETS + FM_ED_RECIPES_MAX, FM_ED_LIST_ROWS = 1 + FM_ED_RECIPE_SLOTS + FM_ED_LIST_IDS };
struct FM_EditorRecipeList {
    struct FM_EditorRecipeRow row[FM_ED_LIST_ROWS];
    uint8_t film[FM_ED_LIST_IDS];           /* place in model.films; FM_ED_FILMS_MAX: not on the card */
    uint8_t rows, built;
    uint32_t revision;                      /* of the bank the rows were made from */
    int16_t at, top, back;                  /* focused row, first one on screen, where LEFT came from */
    int8_t id;                              /* of the focused row */
    uint8_t pick;                           /* 1..7: the next OK gives that C slot its recipe */
    uint8_t panel, line;                    /* enum recipe_panel, its focused line */
    uint8_t count;                          /* recipes there were when one was asked to be erased, or 0 */
    int8_t gone;                            /* that one */
    struct FM_EditorSnapshot base;          /* the edit before the list opened; live: the look in use */
    /* Scrolled by a finger: `cut` pixels of the row `top` are above the list. laid_*: what the last layout has. */
    int16_t cut, laid_top, laid_from;
    uint16_t layer;
    uint8_t sliding, stopped;               /* a finger moves it; the touch that stopped it is no tap */
    float speed, rest;                      /* after the finger, px/s down the list; the part of a pixel left over */
    int drag;
    double tick_ms;
    uint8_t touched;                        /* the focused row was chosen, by a key or a tap */
    uint8_t running;                        /* a held key goes through the rows: live view takes on the last one */
    uint32_t ran_ms;
};

struct FM_EditorPage {
    struct FM_EditorModel model;
    int height;
    uint8_t asks;               /* FM_ED_ASK_* */

    int tool, param[T_COUNT], level;
    int preset;     /* id of the recipe the edit came from; live: of the one in use */
    int slot, var_new_focus;
    int subtool, sub_idx, mix_band, grade_zone, curve_ch, fx;
    int wb_edit;
    int folded;   /* sidebar: sections folded shut, a bit per tool; all open at the start */
    int rail;     /* sidebar: the tab rail of the tools has the keys */
    int shift_b;  /* sidebar: WB SHIFT has a row per axis; 1 = the B row is focused */
    int side_scroll;
    int crop_guide, crop_angle_open, crop_bar, crop_cell;
    int summary_row, summary_scroll; /* the Q drawer's EDITS page rows */
    int sheet, sheet_row, sheet_col, sheet_tabs; /* Q drawer: col 0 EDITS, 1 SAVE; tabs: cursor on SAVE | EDITS */
    int recipes;                                 /* the recipe list is open */
    struct FM_EditorRecipeList list;
    int8_t editing;                              /* live: id of the recipe in the editor, -1 the camera's settings */
    int8_t edit_slot;                            /* live: C1..C7 slot the edit was opened from, or FM_ED_NO_SLOT */
    uint8_t started, chosen;                     /* live: the list was opened; a recipe was chosen here */
    struct FM_EditorSnapshot first;              /* live: the look at the start */
    int8_t naming_item;                          /* the recipe being renamed, or a FM_ED_NAME_* */
    uint8_t film_saving;                         /* the film is being written: no key acts */
    int8_t naming_slot;                          /* C1..C7 the new recipe goes to, or FM_ED_NO_SLOT */
    uint8_t naming;                              /* the new recipe's name keyboard is open */
    int zoom, zoom_x, zoom_y;   /* 1, 2, 4; -100..+100 of the room */
    uint8_t dev_shown, dev_start;
    double dev_at;
    uint16_t dev_layer, note_layer;
    double note_at;
    uint8_t note_start;
    char note_text[24];
    uint16_t hud_layers[3];
    uint8_t hud_active, hud_kick_pending, hud_kicked, hud_focus_on, key_input;
    double hud_last, hud_frame;
    float hud_op;
    double trash_down;
    uint8_t trash_held, trash_fired;
    uint16_t trash_layer;
    uint8_t key_held;           /* the key event is a repeat of a held key */
    float ruler_x;              /* the ruler's left edge inside its panel */
    int drag_v0, drag_x0, drag_y0;
    struct fader toast, angle;
    struct slide_anim anim_dial, anim_choice, anim_wb, anim_sub, anim_sheet, anim_bar, anim_recipes;
    struct glide stripe_glide, marker_glide, choice_glide;
    uint8_t wb_pick_focus, picker, pick_state;      /* picker: 1 WB, 2 COLOR MIX; enum FM_EditorPick */
    uint8_t pick_corrected;     /* the second look, at the picture the first one gave */
    int pick_x, pick_y, pick_streak, pick_k, pick_r, pick_b;
    double pick_last;
    uint8_t pick_rgb[3];
    int pick_band;
    uint8_t pick_weight[FM_ED_ADV_BANDS];   /* COLOR MIX pick: band weights 0..100 while picking */
    uint32_t pick_looked;                   /* when the color under the cross was read */
    uint8_t mix_picked;                     /* COLOR MIX has a kept pick (page state only) */
    uint8_t mix_weight[FM_ED_ADV_BANDS];    /* weights of the kept pick */
    int8_t mix_base[FM_ED_ADV_BANDS][FM_ED_ADV_SLIDERS]; /* band values when the pick was kept */
    int8_t mix_delta[FM_ED_ADV_SLIDERS];    /* the picked delta, one per slider */
    struct FM_RawDevelopParams pick_saved;
    uint16_t pick_layer;
    int bar_slot;
    uint8_t last_touch;
    uint8_t saved_seen, refused_seen, fallback_seen, close_saved;
    uint8_t confirm, confirm_choice;        /* FM_ED_CONFIRM_*, choice 0/1 */
    uint8_t chrome, chrome_start;           /* FM_ED_CHROME_*; frames before the clock runs */
    double chrome_at;
    /* The controls fade out under the Q drawer as it opens and back in as it closes. */
    uint8_t veil, veil_start;               /* FM_ED_VEIL_*; frames before the clock runs */
    double veil_at;
    uint8_t sheet_drawn, sheet_leaving;     /* the save sheet on its way out; frames before its clock */
    double sheet_left_at;
    uint8_t variants_loaded;
    struct FM_EditorVariantsSave clean_variants;
    struct FM_EditorBatch batch;
    struct FM_EditorPhotos photos;          /* over live view: the strip PLAY opens */
    int photos_drag;
    char toast_text[48];
};

/* How the picture plane shows the photo: the crop in 1/10000 of it before its quarter turns. */
struct FM_EditorView {
    struct FM_EditorCropRect crop;
    uint8_t zoom;               /* 1, 2, 4 */
    int8_t pan_x, pan_y;        /* -100..+100 of the room, as seen */
    uint8_t turn;
    int8_t angle;               /* straighten, half-degrees clockwise: drawn, not developed */
};

void FM_EditorPage_open(struct FM_EditorPage *page, const struct FM_EditorHost *host, const char *frame_name);
/* Another group photo's RAW conversion is open: start its edit from the batch recipe. */
void FM_EditorPage_reopen(struct FM_EditorPage *page, const char *frame_name, unsigned int turn);
void FM_EditorPage_key(struct FM_EditorPage *page, enum FM_EditorKey key, int pressed, int repeated);
void FM_EditorPage_root(struct FM_EditorPage *page, int height);
/* The body's Focal theme for drawers; valid until the next call. Returns 1 when it is another one. */
struct Focal_Theme;
int FM_EditorPage_setTheme(const struct Focal_Theme *theme);
/* After every key, touch and driver step: develops what the screen shows and returns FM_ED_ASK_* once.
 * Over live view rd is 0. */
unsigned int FM_EditorPage_step(struct FM_EditorPage *page, struct FM_RawDevelop *rd);
/* Over live view, before the host closes the page itself (half-press, PLAY): what the camera goes on with. */
void FM_EditorPage_leave(struct FM_EditorPage *page, int shoot);
void FM_EditorPage_view(const struct FM_EditorPage *page, struct FM_EditorView *out);
/* Over live view: opens the strip of recent photos in memory the host lends until FM_EditorPhotos_idle after it closed.
 * 0 when something else has the screen. */
int FM_EditorPage_photos(struct FM_EditorPage *page, const struct FM_PlaybackCardIO *io, const struct FM_EditorPhotosMemory *memory);
/* The look on screen, or on the list the one in use, for the photo. */
void FM_EditorPage_look(struct FM_EditorPage *page, struct FM_EditorRecipe *out);

#endif
