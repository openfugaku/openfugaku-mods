#include "api.h"
#include "fm_stock_film_state.h"
#include "fm_stock_film_picker.h"
#include "stock_settings_xp5_target.generated.h"

extern uint32_t FM_StockFilmHiddenKeys(void) __attribute__((weak));

/* The body's stored film settings: FILM SIMULATION first, then any other list
 * that stores a film (the X-E5's film dial slots FS1 to FS3). */
#define OCCURRENCES STOCK_SETTINGS_XP5_FILM_SETTINGS_COUNT
_Static_assert(OCCURRENCES >= 1 && OCCURRENCES <= FM_FILM_OCCURRENCES, "film setting occurrences");
/* Each film list's setting with its ACROS and MONOCHROME variant settings: the
 * still list first, then the movie list. */
#define FAMILIES (STOCK_SETTINGS_XP5_FILM_FAMILY_SETTINGS_COUNT / 3)
_Static_assert(STOCK_SETTINGS_XP5_FILM_FAMILY_SETTINGS_COUNT % 3 == 0 && FAMILIES >= 1, "film family triples");

int FM_StockSettingsXp5FilmSetting(unsigned int occurrence)
{
    return occurrence < OCCURRENCES ? (int)STOCK_SETTINGS_XP5_FILM_SETTINGS[occurrence] : -1;
}

static struct FM_StockFilmState state;
static struct FM_StockSettings settings = {.state = &state};

int FM_StockSettingsXp5StoredKey(int setting)
{
    int raw = menu_setting_get_raw(setting, 0);
    int key = menu_setting_value_map(setting, raw, 1, 0);
    if (FM_StockSettingsXp5Group(key) < 0 || menu_setting_value_map(setting, key, 0, 1) != raw)
        return -1;
    return key;
}

static void sample(void)
{
    int stored[FM_FILM_OCCURRENCES];
    for (unsigned int i = 0; i < OCCURRENCES; ++i)
        stored[i] = FM_StockSettingsXp5StoredKey(FM_StockSettingsXp5FilmSetting(i));
    int effective = menu_setting_value_get(FM_StockSettingsXp5FilmSetting(0));
    uint32_t feature = FM_StockFilmHiddenKeys ? FM_StockFilmHiddenKeys() : 0;
    FM_StockSettingsXp5Sample(&state, stored, OCCURRENCES, effective, feature);
}

struct FM_StockSettings *FM_StockSettingsCamera(void)
{
    sample();
    return &settings;
}

/* A film key as a leaf: a family parent (ACROS 20, MONOCHROME 7) is the variant
 * its list remembers in the next two settings of `setting`'s list. -1 when it
 * is no film or the variant does not read. */
static int leaf_key(int key, int acros_setting, int monochrome_setting)
{
    int group = FM_StockSettingsXp5Group(key);
    if (group < 0)
        return -1;
    if (key != 20 && key != 7)
        return key;
    int leaf = menu_setting_value_get(key == 20 ? acros_setting : monochrome_setting);
    return FM_StockSettingsXp5Group(leaf) == key && leaf != key ? leaf : -1;
}

/* The films that stay offered in the list of `setting`, whose family lists
 * `acros_setting` and `monochrome_setting` belong to the list `main`: the
 * selected and stored film of the main still list, of `main` and of `setting`,
 * and the stored film of every film list (the FS slots). False when one of them
 * does not read, which the caller treats as not filtering. */
static bool film_keep(int main, int acros_setting, int monochrome_setting, int setting, uint32_t *keep)
{
    int still = FM_StockSettingsXp5FilmSetting(0);
    int keys[FM_FILM_OCCURRENCES + 5];
    keys[0] = leaf_key(menu_setting_value_get(still), still + 1, still + 2);
    keys[1] = leaf_key(menu_setting_value_get(main), acros_setting, monochrome_setting);
    keys[2] = leaf_key(FM_StockSettingsXp5StoredKey(main), acros_setting, monochrome_setting);
    keys[3] = leaf_key(menu_setting_value_get(setting), acros_setting, monochrome_setting);
    keys[4] = leaf_key(FM_StockSettingsXp5StoredKey(setting), acros_setting, monochrome_setting);
    for (unsigned int i = 0; i < OCCURRENCES; ++i) {
        int slot = FM_StockSettingsXp5FilmSetting(i);
        keys[5 + i] = leaf_key(FM_StockSettingsXp5StoredKey(slot), slot + 1, slot + 2);
    }
    *keep = 0;
    for (unsigned int i = 0; i < 5 + OCCURRENCES; ++i) {
        if (keys[i] < 0)
            return false;
        *keep |= UINT32_C(1) << keys[i];
    }
    return true;
}

bool FM_StockSettingsXp5FilmPicker(int index, int setting, struct FM_StockFilmPicker *out)
{
    int occurrence = FM_StockSettingsXp5FilmPicker_occurrence(index);
    void *shadow = FM_StockSettingsXp5FilmPicker_shadow();
    if (occurrence < 0 || !shadow || FM_StockSettingsXp5FilmSetting((unsigned int)occurrence) != setting)
        return false;

    sample();
    uint32_t hidden = FM_StockSettingsXp5Hidden(&state);
    uint32_t keep;
    if (!hidden || !film_keep(setting, setting + 1, setting + 2, setting, &keep))
        return false;

    *out = (struct FM_StockFilmPicker){
        .shadow = shadow,
        .settings = {setting, setting + 1, setting + 2},
        .family_cursor = {menu_setting_value_get(setting + 1), menu_setting_value_get(setting + 2)},
        .hidden = hidden,
        .protected = keep,
    };
    return true;
}

/* The film list of a stock setting, for the row availability hook in
 * stock-settings/xp5/film-rows: its scope (0 main list, 1 ACROS variants, 2
 * MONOCHROME variants), the keys the preferences hide, the keys that stay
 * offered and whether every selection read. A selection of a family parent
 * protects the variant it remembers, and a family list also keeps the film
 * of the list it belongs to and the variant it remembers, as the shadow copy
 * of the picker does. False for any other setting. */
bool FM_StockSettingsXp5FilmList(int setting, int *scope, uint32_t *hidden, uint32_t *protected,
                                 bool *resolved)
{
    /* A film list setting, its scope, the setting of the list it belongs to,
     * and the settings of that list's ACROS and MONOCHROME variants: the movie
     * list keeps them apart from the still list's. */
    const unsigned int *families = STOCK_SETTINGS_XP5_FILM_FAMILY_SETTINGS;
    unsigned int at = 0;
    while (at < 3 * FAMILIES && (int)families[at] != setting)
        ++at;
    if (at == 3 * FAMILIES)
        return false;
    const unsigned int *family = families + at - at % 3;

    sample();
    uint32_t keep = 0;
    bool read = film_keep((int)family[0], (int)family[1], (int)family[2], setting, &keep);
    *scope = (int)(at % 3);
    *hidden = FM_StockSettingsXp5Hidden(&state);
    *protected = read ? keep : 0;
    *resolved = read;
    return true;
}
