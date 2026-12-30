#include "saved_set.h"
#include "../lib/settings/generated/hide_films.generated.h"

static const unsigned int keys[] = {
    0,
#define FM_STOCK_FILM(key, name, tag, label) [SETTINGS_HIDE_FILMS_HIDDEN_ITEM_##tag] = key,
#include "fm_stock_film_names.def"
#undef FM_STOCK_FILM
};

bool FM_HideFilmsDecode(const char *text, size_t length, uint32_t *hidden)
{
    settings_hide_films_t saved;
    if (json_parse_settings_hide_films_with_len(text, length, &saved))
        return false;
    uint32_t mask = 0;
    for (size_t i = 0; i < saved.hidden.n; ++i) {
        unsigned int id = saved.hidden.items[i];
        if (!id || id >= sizeof keys / sizeof keys[0])
            return false;
        uint32_t bit = UINT32_C(1) << keys[id];
        if (mask & bit)
            return false;
        mask |= bit;
    }
    *hidden = mask;
    return true;
}

int FM_HideFilmsEncode(uint32_t hidden, struct x70_json_writer *writer)
{
    settings_hide_films_t saved = {0};
    for (size_t id = 1; id < sizeof keys / sizeof keys[0]; ++id)
        if (hidden & (UINT32_C(1) << keys[id]))
            saved.hidden.items[saved.hidden.n++] = (settings_hide_films_hidden_item_t)id;
    return json_emit_settings_hide_films(&saved, NULL, writer);
}
