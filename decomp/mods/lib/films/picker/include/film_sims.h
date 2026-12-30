#ifndef FILM_SIMS_H
#define FILM_SIMS_H

#include "fm_built_in_film_lists.h"
#include "fm_film_table.h"
#include "fm_film_recipe_data.h"

/* Native film codes; wider selections use named preference ownership. */
#define FILM_FIRST 14
/* A card film's picker choice key and ui_apply_setting(FILM_NATIVE_SETTING) value: its
 * conversion row (stock films' rows equal their native values, the X100VI
 * films take rows 14..18, card films 19.. in ID order; generate.py). The
 * converter maps the row to the stored film value, the ID. */
#define FILM_USER_KEY(id) (FILM_FIRST + FILM_COUNT + (id) - FILM_USER_FIRST)
#define FILM_RESOURCE_FIRST 0xde7

extern const struct film_recipe film_recipes[FILM_COUNT];
/* Still developments of each film: the X100VI films' working-code recipes (film_still_working 1), the others'
 * film_recipes. */
extern const struct film_recipe film_still_recipes[FILM_COUNT];
extern const unsigned char film_still_working[FILM_COUNT];
/* 1: at COLOR SPACE sRGB the film's still develops with its sRGB recipe (film_recipes), so no pass converts it. */
extern const unsigned char film_still_srgb_direct[FILM_COUNT];
/* Built-in copy sources, slug order of film_icon_names (film_gen.h). */
extern const struct film_recipe film_sources[FILM_SOURCE_COUNT];
extern const unsigned char film_source_values[FILM_SOURCE_COUNT];
struct film_description {
    unsigned int resource, count;
    const unsigned short *lines[3];
};
extern const struct film_description film_descriptions[FILM_COUNT];

/* Films loaded from FUJIMOD\FILMS\NNN*.JSN (editor-design.md). The ID is the
 * file-name number, FILM_USER_FIRST..FILM_USER_LAST; at most
 * FILM_USER_CAPACITY are loaded, lowest IDs first. */
#define FILM_TEXT_SIZE 4096
#define FILM_NAME_MAX 27                /* supplementary string capacity */
#define FILM_LINE_MAX 40                /* description line, characters */
/* Description lines wrap at the stock X70 panel's line width (its longest
 * line, "Soft color and enhanced", is 23 characters in the help font). */
#define FILM_DESCRIPTION_WIDTH 22
#define FILM_FILE_NAME_MAX 13           /* 8.3 plus terminator */

#ifdef FM_FILM_AUTHORED_METADATA
enum {
    FILM_AUTHORED_CURVE = 1u << 0,
    FILM_AUTHORED_MATRIX = 1u << 1,
    FILM_AUTHORED_CHROMA = 1u << 2,
    FILM_AUTHORED_LUMA = 1u << 3,
};
#endif

struct film_user {
    unsigned int id;                    /* 0: slot unused */
    struct film_recipe recipe;
    unsigned int icon_picker, icon_q;   /* bitmap resources */
    unsigned int line_count;
    unsigned short lines[3][FILM_LINE_MAX + 1];   /* plain Unicode (help font) */
    char name[FILM_NAME_MAX + 1];
    char file[FILM_FILE_NAME_MAX];
    char author[128];
    char icon_letters[5];          /* text: icon letters, or empty for a pack slug */
    unsigned int after_color;           /* insert before Neutral/monochrome */
    unsigned short tool_sources[5];     /* curve, mix, color, tone, channels */
    unsigned int builtin;               /* 0: card file; else a compiled-in built-in card
                                           film (fm_film_files.h), FILM_BUILTIN_CARD_IGNORED
                                           when an identical card file was ignored */
#ifdef FM_FILM_AUTHORED_METADATA
    unsigned int authored_groups;       /* groups explicitly present in the effective document */
#endif
#ifdef FM_FILM_BASE_METADATA
    unsigned int base;                  /* film_sources index of the document's base */
#endif
#ifdef FM_FILM_RGB_CURVES
    unsigned int rgb;                   /* a curve for each channel: recipe.points is red's */
    unsigned short points_g[28], points_b[28];
#endif
};
#define FILM_BUILTIN_CARD_IGNORED 2

struct film_user_state {
    unsigned int count;                 /* loaded films, slots [0, count) */
    unsigned int generation;            /* bumped after each table rebuild */
    struct film_user films[FILM_USER_CAPACITY];
};
extern struct film_user_state film_users;
/* Prefix of the loaded SD card table available for filename references. */
unsigned int FM_FilmIdentity_loadedCount(void);

const struct film_user *film_user_find(unsigned int id);
/* Code with a layer is built without the target's header and sees a shorter struct film_user on some targets: it takes
 * a loaded film from here, never from film_users.films, and its channel curves from film_user_curves. */
const struct film_user *film_user_at(unsigned int index);
/* The film's green and blue curves; 0 and recipe.points in both when it has one curve for all. */
int film_user_curves(const struct film_user *film, unsigned short green[28], unsigned short blue[28]);
/* Replace (in place) or insert one loaded film, in ID order; -1 when the table
 * is full and the ID is not loaded. Remove drops one entry. Both leave the
 * picker tables stale until film_user_publish. */
int film_user_store(const struct film_user *film);
void film_user_remove(unsigned int id);
/* Rebuild picker children, records and text resources from film_users and the hidden set. */
void film_user_rebuild(void);
/* Rebuild them and announce the films to lib/films. */
void film_user_publish(void);
/* Shared installed catalog in native picker order. Resources preserve the
 * stock caption; identities use stable names or card filenames. */
unsigned int film_catalog_count(void);
int film_hidden(unsigned int id);
int film_installed(unsigned int id);
extern unsigned int film_visible_count;
/* Number of stock rows, plus built-ins when registered. */
unsigned int film_static_rows(void);
int film_catalog_id(unsigned int index);
int film_catalog_index(int id);
const char *film_catalog_label(unsigned int index);
const char *film_capture_name(unsigned int key);
unsigned int film_catalog_resource(unsigned int index);
unsigned int film_catalog_value_resource(unsigned int index);
unsigned int film_catalog_stock_value_resource(int id);
unsigned int film_catalog_icon(unsigned int index);
unsigned int film_identity_icon(int id);

extern volatile unsigned int film_builtin_enabled, film_cards_enabled;
void film_register_cards(void);
/* A body whose added films come in sets, each a mod's (its film body header's FILM_BODY_SET_OF; X-Pro3: set 1 is KO's
 * film sims): the set's mod registers it at boot, and its rows show and its recipes run while it is enabled. Set 0
 * is film-sims' own, film_register_builtin. Defined only for such a body (lib/films xpp/choice.c). */
void film_register_set(unsigned int set);
void film_set_enabled(unsigned int set, int enabled);
/* An added film's key is offered: film-sims and the key's set are enabled. */
int FM_filmAddedEnabled(unsigned int key);
/* Every static film (stock and built-in) in picker row order: its enum and its
 * picker icon (generate.py, PICKER_ORDER); film_user.c declares its records. */
extern const unsigned int film_static_order[FILM_STATIC_CHOICES];
extern const unsigned int film_static_stock_value_resources[FILM_STATIC_CHOICES];
extern const unsigned int film_static_icons[FILM_STATIC_CHOICES];

#include "film_live_override.h"

#endif
