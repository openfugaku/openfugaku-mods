#ifndef FM_STOCK_FILM_STATE_H
#define FM_STOCK_FILM_STATE_H

#include "../../include/target/fm_stock_settings_provider.h"

/* Stored film lists a body can have: FILM SIMULATION and up to three more. */
#define FM_FILM_OCCURRENCES 4
#define FM_FILM_ROWS 14

struct FM_StockFilmOwner {
    FM_SettingOwner id;
    uint32_t hidden;
};

struct FM_StockFilmState {
    struct FM_StockFilmOwner owners[4];
    uint32_t feature_hidden;
    uint32_t protected;
    int selected;
    int effective;
    bool resolved;
    FM_SettingRevision revision;
};

struct FM_StockSettings {
    struct FM_StockFilmState *state;
};
/* `stored` holds the stored key of each of the body's `count` film settings. */
void FM_StockSettingsXp5Sample(struct FM_StockFilmState *, const int *stored, unsigned int count,
                               int effective, uint32_t feature_hidden);
uint32_t FM_StockSettingsXp5Hidden(const struct FM_StockFilmState *);
int FM_StockSettingsXp5Group(int key);
/* The body's film setting of occurrence 0 (FILM SIMULATION) and its other stored film lists, or -1. */
int FM_StockSettingsXp5FilmSetting(unsigned int occurrence);

/* Implemented by the camera runtime: the sampled state and one stored key. */
const struct FM_StockFilmState *FM_StockSettingsXp5Film(void);
int FM_StockSettingsXp5StoredKey(int setting);

#endif
