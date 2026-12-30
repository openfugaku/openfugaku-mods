#include "fm_stock_film_state.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const struct FM_SettingRef film = {.setting = FM_SETTING(FilmSimulation)};

static struct FM_SettingRead snapshot(struct FM_StockSettings *service)
{
    struct FM_SettingRead read;
    assert(FM_StockSettingsRead(service, film, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    return read;
}

static struct FM_SettingChoice choice(struct FM_StockSettings *service, const char *name)
{
    struct FM_SettingSelection selection;
    struct FM_SettingRead read = snapshot(service);
    assert(FM_StockSettingsFindName(service, film, read.revision, name, &selection));
    for (size_t i = 0; i < read.choice_count; ++i) {
        struct FM_SettingChoice candidate;
        assert(FM_StockSettingsChoice(service, film, read.revision, i, &candidate) == FM_SETTING_READ_OK);
        if (candidate.key == selection.key)
            return candidate;
    }
    assert(0);
    return (struct FM_SettingChoice){0};
}

int main(void)
{
    struct FM_StockFilmState state = {0};
    struct FM_StockSettings service = {.state = &state};
    const int stored[] = {21, 8, 17, 1};
    assert(FM_StockSettingsDescribe(&service, film.setting).support[FM_SETTING_READ] == FM_SETTING_SUPPORTED);
    assert(FM_StockSettingsDescribe(&service, film.setting).support[FM_SETTING_APPLY] == FM_SETTING_UNSUPPORTED);
    assert(!FM_StockSettingsAvailable(&service, film));

    uint32_t hidden = (1u << 20) | (1u << 7) | (1u << 19);
    FM_StockSettingsXp5Sample(&state, stored, FM_FILM_OCCURRENCES, 15, hidden);
    struct FM_SettingRead read = snapshot(&service);
    assert(read.choice_count == 14 && read.has_selected && read.selected == 20);
    assert(read.has_effective && strcmp(read.effective.film, "classic_neg") == 0 && !read.unresolved);
    assert(FM_StockSettingsAvailable(&service, film));
    assert(FM_StockSettingsRead(&service, film, FM_SETTING_STARTUP_READ, &read) == FM_SETTING_READ_DENIED);
    assert(FM_StockSettingsRead(&service, film, FM_SETTING_PUBLISHED_READ, &read) == FM_SETTING_READ_DENIED);
    assert(!FM_StockSettingsAvailable(&service,
        (struct FM_SettingRef){film.setting, FM_SETTING_BANK_EDIT, 1, 1}));

    assert(choice(&service, "acros").availability.shown);
    assert(!choice(&service, "acros").availability.requested_shown);
    assert(choice(&service, "monochrome").availability.shown);
    assert(!choice(&service, "eterna_bleach_bypass").availability.shown);
    assert(choice(&service, "sepia").availability.shown);

    struct FM_SettingRuleRequest hide = {
        .rule = FM_SETTING_HIDE, .owner = 1, .choice_only = true,
        .selection = {.key = 5, .revision = snapshot(&service).revision}, .active = true,
    };
    assert(FM_StockSettingsRule(&service, film, &hide) == FM_SETTING_REASON_NONE);
    assert(!choice(&service, "sepia").availability.shown);
    assert(FM_StockSettingsRule(&service, film, &hide) == FM_SETTING_STALE_REVISION);
    hide.selection.revision = snapshot(&service).revision;
    hide.owner = 2;
    assert(FM_StockSettingsRule(&service, film, &hide) == FM_SETTING_REASON_NONE);
    hide.selection.revision = snapshot(&service).revision;
    hide.owner = 1;
    hide.active = false;
    assert(FM_StockSettingsRule(&service, film, &hide) == FM_SETTING_REASON_NONE);
    assert(!choice(&service, "sepia").availability.shown);
    hide.selection.revision = snapshot(&service).revision;
    hide.owner = 2;
    assert(FM_StockSettingsRule(&service, film, &hide) == FM_SETTING_REASON_NONE);
    assert(choice(&service, "sepia").availability.shown);

    FM_SettingRevision before = snapshot(&service).revision;
    FM_StockSettingsXp5Sample(&state, stored, FM_FILM_OCCURRENCES, -1, hidden);
    assert(snapshot(&service).unresolved);
    assert(choice(&service, "eterna_bleach_bypass").availability.shown);
    assert(!choice(&service, "eterna_bleach_bypass").availability.requested_shown);
    struct FM_SettingChoice stale;
    assert(FM_StockSettingsChoice(&service, film, before, 0, &stale) == FM_SETTING_READ_STALE);
    FM_StockSettingsXp5Sample(&state, stored, FM_FILM_OCCURRENCES, 15, 0);
    assert(choice(&service, "eterna_bleach_bypass").availability.requested_shown);

    /* A body with one stored film list (the X-S20) protects only that list's film and the effective one. */
    FM_StockSettingsXp5Sample(&state, stored, 1, 15, 0);
    assert(state.resolved && state.protected == ((1u << 21) | (1u << 15)));
    FM_StockSettingsXp5Sample(&state, stored, 0, 15, 0);
    assert(!state.resolved);
    FM_StockSettingsXp5Sample(&state, stored, FM_FILM_OCCURRENCES + 1, 15, 0);
    assert(!state.resolved);
    FM_StockSettingsXp5Sample(&state, stored, FM_FILM_OCCURRENCES, 15, 0);
    assert(choice(&service, "eterna_bleach_bypass").availability.requested_shown);

    /* Protect every filter variant independently in the main list, FS1–FS3
     * and the effective film. The other family should still be hidden. */
    for (int acros = 0; acros <= 1; ++acros) {
        uint32_t group = acros ? 20 : 7;
        const char *name = acros ? "acros" : "monochrome";
        const char *other = acros ? "monochrome" : "acros";
        for (int variant = 1; variant <= 4; ++variant) {
            for (int slot = 0; slot <= FM_FILM_OCCURRENCES; ++slot) {
                int sample[FM_FILM_OCCURRENCES + 1] = {0};
                sample[slot] = group + variant;
                FM_StockSettingsXp5Sample(&state, sample, FM_FILM_OCCURRENCES, sample[FM_FILM_OCCURRENCES], hidden);
                assert(state.protected == (1u | (1u << sample[slot])));
                read = snapshot(&service);
                assert(!read.unresolved && read.has_selected && read.has_effective);
                assert(read.selected == (slot == 0 ? group : 0));
                assert(!strcmp(read.effective.film, slot == FM_FILM_OCCURRENCES ? name : "provia"));
                struct FM_SettingChoice row = choice(&service, name);
                assert(row.key == group);
                assert(!row.availability.requested_shown && row.availability.shown);
                assert(!choice(&service, other).availability.shown);
            }
        }
    }
    puts("XP5 film provider checks passed");
}
