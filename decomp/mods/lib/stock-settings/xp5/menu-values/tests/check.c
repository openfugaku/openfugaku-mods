/* The part through the stock settings service, against the check's own
 * stock (stock.c): what it describes, the choices and the value it reads,
 * and an apply from its admission to stock's completion. */
#include <stdio.h>
#include <string.h>
#include "change.h"
#include "fm_stock_settings.h"
#include "stock.h"


/* The caller's part: it asks for the outcome once for each notification. */
static struct FM_StockSettings *asked_stock;
static FM_SettingToken asked;
void Check_notify(unsigned int code)
{
    struct FM_SettingOutcome outcome;
    (void)code;
    if (asked)
        (void)FM_StockSettingsOutcome(asked_stock, asked, &outcome);
}

static int expect(const char *name, int condition)
{
    if (!condition)
        printf("FAIL %s\n", name);
    return condition;
}

/* A setting the part does not bind, named only by this check. */
FM_STOCK_SETTING_DEFINE(Iso, NULL)

static struct FM_SettingRef live(const struct FM_StockSetting *setting)
{
    return (struct FM_SettingRef){setting, FM_SETTING_LIVE, 0, 0};
}

static const char *shown(const struct FM_SettingValue *value)
{
    return value->form == FM_SETTING_FILM_NAME ? value->film : value->name;
}

/* The place of the choice with key, or -1. */
static int place(struct FM_StockSettings *stock, struct FM_SettingRef ref,
                 const struct FM_SettingRead *read, uint32_t key)
{
    struct FM_SettingChoice choice;
    size_t index;
    for (index = 0; index < read->choice_count; ++index)
        if (FM_StockSettingsChoice(stock, ref, read->revision, index, &choice) == FM_SETTING_READ_OK &&
            choice.key == key)
            return (int)index;
    return -1;
}

int main(void)
{
    struct FM_StockSettings *stock = FM_StockSettingsBody();
    const struct FM_StockSettingsXp5State *state = &FM_StockSettingsXp5_state;
    const struct FM_SettingRef film = live(FM_SETTING(FilmSimulation));
    const struct FM_SettingRef white_balance = live(FM_SETTING(WhiteBalance));
    const struct FM_SettingRef dynamic_range = live(FM_SETTING(DynamicRange));
    struct FM_SettingDescription description;
    struct FM_SettingRead read, again;
    struct FM_SettingChoice choice;
    struct FM_SettingRequest request, second;
    struct FM_SettingOutcome outcome;
    FM_SettingRevision first_revision;
    int ok = 1, count = 0;

    Check_reset();

    /* What is described. */
    count = FM_StockSettingsDescribe(stock, FM_SETTING(FilmSimulation)).support[FM_SETTING_READ] ==
                FM_SETTING_SUPPORTED;
    count += FM_StockSettingsDescribe(stock, FM_SETTING(WhiteBalance)).support[FM_SETTING_READ] ==
                FM_SETTING_SUPPORTED;
    count += FM_StockSettingsDescribe(stock, FM_SETTING(DynamicRange)).support[FM_SETTING_READ] ==
                FM_SETTING_SUPPORTED;
    ok &= expect("three settings are bound", count == 3);
    description = FM_StockSettingsDescribe(stock, FM_SETTING(FilmSimulation));
    ok &= expect("read, choices and apply are supported",
                 description.support[FM_SETTING_READ] == FM_SETTING_SUPPORTED &&
                 description.support[FM_SETTING_CHOICES] == FM_SETTING_SUPPORTED &&
                 description.support[FM_SETTING_APPLY] == FM_SETTING_SUPPORTED &&
                 description.support[FM_SETTING_PREVIEW] == FM_SETTING_UNSUPPORTED &&
                 description.value_forms == FM_SETTING_VALUE_FORM(FM_SETTING_FILM_NAME));
    ok &= expect("a setting that is not bound is not described",
                 FM_StockSettingsDescribe(stock, FM_SETTING(Iso)).support[FM_SETTING_READ] ==
                     FM_SETTING_UNKNOWN &&
                 FM_StockSettingsRead(stock, live(FM_SETTING(Iso)), FM_SETTING_UI_READ, &read) ==
                     FM_SETTING_READ_DENIED);
    ok &= expect("no startup read",
                 FM_StockSettingsRead(stock, film, FM_SETTING_STARTUP_READ, &read) ==
                     FM_SETTING_READ_DENIED);

    /* The value and the list are stock's. */
    ok &= expect("film reads", FM_StockSettingsRead(stock, film, FM_SETTING_UI_READ, &read) ==
                 FM_SETTING_READ_OK);
    ok &= expect("PROVIA is shown and selected", read.has_selected && read.selected == 0 &&
                 read.has_effective && !strcmp(shown(&read.effective), "PROVIA/STANDARD") &&
                 read.has_effective_key && read.effective_key == 0 && !read.unresolved);
    ok &= expect("fourteen films, allowed", read.choice_count == 14 && read.availability.allowed &&
                 read.availability.shown);
    first_revision = read.revision;
    ok &= expect("the list is in stock's order",
                 FM_StockSettingsChoice(stock, film, read.revision, 1, &choice) == FM_SETTING_READ_OK &&
                 choice.key == 3 && !strcmp(shown(&choice.value), "Velvia/VIVID") &&
                 !strcmp(choice.saved_name, "velvia") && choice.availability.allowed &&
                 FM_StockSettingsChoice(stock, film, read.revision, 11, &choice) == FM_SETTING_READ_OK &&
                 choice.key == 20 && !strcmp(shown(&choice.value), "ACROS"));
    ok &= expect("no choice past the list",
                 FM_StockSettingsChoice(stock, film, read.revision, 14, &choice) ==
                     FM_SETTING_READ_INVALID);
    ok &= expect("another revision is stale",
                 FM_StockSettingsChoice(stock, film, read.revision + 7, 0, &choice) ==
                     FM_SETTING_READ_STALE);
    ok &= expect("the same list keeps its revision",
                 FM_StockSettingsRead(stock, film, FM_SETTING_UI_READ, &again) == FM_SETTING_READ_OK &&
                 again.revision == first_revision);
    ok &= expect("white balance and dynamic range read",
                 FM_StockSettingsRead(stock, white_balance, FM_SETTING_UI_READ, &read) ==
                     FM_SETTING_READ_OK && read.choice_count == 14 &&
                 !strcmp(shown(&read.effective), "AUTO") && read.selected == 0 &&
                 FM_StockSettingsRead(stock, dynamic_range, FM_SETTING_UI_READ, &read) ==
                     FM_SETTING_READ_OK && read.choice_count == 4 &&
                 !strcmp(shown(&read.effective), "DR100") && read.selected == 1);

    /* An apply: stock gets the setting, the key and the shooting display's
     * source, the value follows at once and the token when the machine is
     * back at rest. */
    request = FM_StockSettingsApply(stock, dynamic_range,
                                    (struct FM_SettingSelection){2, read.revision});
    ok &= expect("accepted", request.admission == FM_SETTING_ACCEPTED && request.token);
    ok &= expect("stock got the change", Check_stock.changes == 1 && Check_stock.runs == 1 &&
                 Check_stock.pending_setting == CHECK_DYNAMIC_RANGE && Check_stock.pending_key == 2 &&
                 Check_stock.pending_source == CHECK_SOURCE && state->last_run == 2 && state->last_state == CHECK_WORKING &&
                 state->last_setting == CHECK_DYNAMIC_RANGE && state->last_key == 2);
    ok &= expect("pending while the machine works",
                 FM_StockSettingsOutcome(stock, request.token, &outcome) &&
                 outcome.completion == FM_SETTING_PENDING && outcome.save == FM_SETTING_SAVE_PENDING);
    ok &= expect("the value reads at once",
                 FM_StockSettingsRead(stock, dynamic_range, FM_SETTING_UI_READ, &read) ==
                     FM_SETTING_READ_OK && read.selected == 2 &&
                 !strcmp(shown(&read.effective), "DR200"));
    second = FM_StockSettingsApply(stock, dynamic_range,
                                   (struct FM_SettingSelection){3, read.revision});
    ok &= expect("a second change is refused while the machine works",
                 second.admission == FM_SETTING_REFUSED && second.reason == FM_SETTING_BUSY &&
                 !second.token && Check_stock.changes == 1 && state->refused_busy == 1);
    /* The part ran the step once and cleared the command as stock's loop
     * does; the replies are stock's own to handle. A message stock puts off
     * while it waits leaves the change pending, and the two replies end it
     * in stock's own shooting display. */
    asked_stock = stock;
    asked = request.token;
    ok &= expect("the command is cleared after the step",
                 !Check_stock.has_pending && Check_stock.clears == 1 && Check_stock.runs == 1);
    Check_message(CHECK_OTHER_NOTIFICATION);
    ok &= expect("stock's loop made its pass and waits",
                 Check_stock.empty_passes == 1 && Check_stock.wait_mode && Check_stock.put_off == 1 &&
                 FM_StockSettingsOutcome(stock, request.token, &outcome) &&
                 outcome.completion == FM_SETTING_PENDING);
    Check_message(CHECK_STOPPED);
    ok &= expect("the first reply ends the wait, not the change",
                 !Check_stock.waiting && Check_stock.stock_runs == 1 &&
                 FM_StockSettingsOutcome(stock, request.token, &outcome) &&
                 outcome.completion == FM_SETTING_PENDING);
    Check_message(CHECK_SET);
    ok &= expect("the second ends the change, and the part never ran the step again",
                 check_change_state == 0 && Check_stock.stock_runs == 2 && Check_stock.runs == 3 &&
                 Check_stock.dropped == 0);
    asked = 0;
    ok &= expect("committed at rest", FM_StockSettingsOutcome(stock, request.token, &outcome) &&
                 outcome.completion == FM_SETTING_COMMITTED &&
                 outcome.save == FM_SETTING_SAVE_COMMITTED && state->committed == 1);
    ok &= expect("an unknown token has no outcome",
                 !FM_StockSettingsOutcome(stock, request.token + 9, &outcome));

    /* A change the camera side does not take fails, and stock's value stays. */
    Check_stock.drop_next = 1;
    request = FM_StockSettingsApply(stock, dynamic_range,
                                    (struct FM_SettingSelection){3, read.revision});
    Check_complete();
    ok &= expect("a dropped change fails unchanged", request.admission == FM_SETTING_ACCEPTED &&
                 FM_StockSettingsOutcome(stock, request.token, &outcome) &&
                 outcome.completion == FM_SETTING_FAILED && outcome.failure == FM_SETTING_UNCHANGED &&
                 outcome.save == FM_SETTING_SAVE_NONE && state->failed == 1 &&
                 Check_stock.dynamic_range == 2);

    /* A choice stock holds is offered and refused; one it never listed is
     * no choice. */
    Check_stock.dynamic_range_held = 3;
    ok &= expect("a held choice changes the revision",
                 FM_StockSettingsRead(stock, dynamic_range, FM_SETTING_UI_READ, &again) ==
                     FM_SETTING_READ_OK && again.revision != read.revision && again.choice_count == 4);
    ok &= expect("and reads as not allowed",
                 FM_StockSettingsChoice(stock, dynamic_range, again.revision, 3, &choice) ==
                     FM_SETTING_READ_OK && choice.key == 3 && !choice.availability.allowed);
    request = FM_StockSettingsApply(stock, dynamic_range,
                                    (struct FM_SettingSelection){3, again.revision});
    ok &= expect("its apply is rejected", request.admission == FM_SETTING_REJECTED &&
                 request.reason == FM_SETTING_DISALLOWED);
    request = FM_StockSettingsApply(stock, dynamic_range,
                                    (struct FM_SettingSelection){1, read.revision});
    ok &= expect("an old revision is rejected", request.admission == FM_SETTING_REJECTED &&
                 request.reason == FM_SETTING_STALE_REVISION);
    request = FM_StockSettingsApply(stock, dynamic_range,
                                    (struct FM_SettingSelection){9, again.revision});
    ok &= expect("a key outside the list is rejected", request.admission == FM_SETTING_REJECTED &&
                 request.reason == FM_SETTING_INVALID_CHOICE && Check_stock.changes == 2);

    /* A film group: the row is the group's, the value the filter's. */
    ok &= expect("film reads again", FM_StockSettingsRead(stock, film, FM_SETTING_UI_READ, &read) ==
                 FM_SETTING_READ_OK);
    request = FM_StockSettingsApply(stock, film, (struct FM_SettingSelection){20, read.revision});
    Check_complete();
    ok &= expect("ACROS commits with the remembered filter",
                 request.admission == FM_SETTING_ACCEPTED &&
                 FM_StockSettingsOutcome(stock, request.token, &outcome) &&
                 outcome.completion == FM_SETTING_COMMITTED && Check_stock.film == 22);
    ok &= expect("the group's row is selected and the filter named",
                 FM_StockSettingsRead(stock, film, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
                 read.has_selected && read.selected == 20 && read.effective_key == 22 &&
                 !strcmp(shown(&read.effective), "ACROS+R") && place(stock, film, &read, 20) == 11);
    ok &= expect("a filter is no row of the list", place(stock, film, &read, 22) < 0);

    /* Stock holds the setting's row (the film dial is off C): it reads and
     * is not allowed, and the other settings are. */
    Check_stock.film_held = 1;
    ok &= expect("a held setting reads and is not allowed",
                 FM_StockSettingsRead(stock, film, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
                 !read.availability.allowed && read.availability.shown && read.has_effective &&
                 state->last_row_availability == 2 && !FM_StockSettingsAvailable(stock, film) &&
                 FM_StockSettingsAvailable(stock, white_balance));
    request = FM_StockSettingsApply(stock, film, (struct FM_SettingSelection){0, read.revision});
    ok &= expect("its apply is rejected", request.admission == FM_SETTING_REJECTED &&
                 request.reason == FM_SETTING_DISALLOWED && Check_stock.film == 22);
    Check_stock.film_held = 0;

    /* Away from the shooting display nothing is allowed. */
    check_screen_state = 50;
    ok &= expect("in stock's menu no setting is allowed",
                 !FM_StockSettingsAvailable(stock, film) &&
                 !FM_StockSettingsAvailable(stock, white_balance) &&
                 !FM_StockSettingsAvailable(stock, dynamic_range));
    ok &= expect("and the value still reads",
                 FM_StockSettingsRead(stock, white_balance, FM_SETTING_UI_READ, &read) ==
                     FM_SETTING_READ_OK && read.has_effective);
    request = FM_StockSettingsApply(stock, white_balance,
                                    (struct FM_SettingSelection){7, read.revision});
    ok &= expect("an apply there is rejected and stock is not asked",
                 request.admission == FM_SETTING_REJECTED && Check_stock.white_balance == 0);
    check_screen_state = CHECK_SHOOTING;
    request = FM_StockSettingsApply(stock, white_balance,
                                    (struct FM_SettingSelection){7, read.revision});
    Check_complete();
    ok &= expect("back in the shooting display it commits",
                 request.admission == FM_SETTING_ACCEPTED && Check_stock.white_balance == 7 &&
                 FM_StockSettingsOutcome(stock, request.token, &outcome) &&
                 outcome.completion == FM_SETTING_COMMITTED &&
                 FM_StockSettingsRead(stock, white_balance, FM_SETTING_UI_READ, &read) ==
                     FM_SETTING_READ_OK && !strcmp(shown(&read.effective), "DAYLIGHT"));

    /* A value stock shows that has no name here is unresolved. */
    Check_stock.dynamic_range = 5;
    ok &= expect("an unnamed value is unresolved",
                 FM_StockSettingsRead(stock, dynamic_range, FM_SETTING_UI_READ, &read) ==
                     FM_SETTING_READ_OK && read.unresolved && !read.has_effective &&
                 !read.has_selected);

    /* The trap this part's change path was built around: a wait that
     * begins inside a receive the loop is never given back. The first
     * reply then arrives in the mode the pass began in, the wait is not
     * ended, and the second reply is put off for good. */
    Check_stock.dynamic_range = 1;
    Check_stock.no_pass = 1;
    ok &= expect("dynamic range reads again",
                 FM_StockSettingsRead(stock, dynamic_range, FM_SETTING_UI_READ, &read) ==
                     FM_SETTING_READ_OK);
    request = FM_StockSettingsApply(stock, dynamic_range,
                                    (struct FM_SettingSelection){2, read.revision});
    Check_complete();
    ok &= expect("without the loop's pass the change never ends",
                 request.admission == FM_SETTING_ACCEPTED && check_change_state == CHECK_WORKING &&
                 Check_stock.waiting && FM_StockSettingsOutcome(stock, request.token, &outcome) &&
                 outcome.completion == FM_SETTING_PENDING);
    return ok ? 0 : 1;
}
