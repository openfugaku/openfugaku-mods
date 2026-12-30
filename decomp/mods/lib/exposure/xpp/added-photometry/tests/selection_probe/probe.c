#include <stdio.h>
#include <string.h>

#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"

/* The shared X70 declaration stores a 32-bit mod-region address beside each
 * choice. Use the same descriptor and enrollment callback without that
 * target-only linker record in this 64-bit host executable. */
int x70_stock_choice_enroll(const struct x70_persistent_stock_choice *choice);
#undef X70_STOCK_CHOICE
#define X70_STOCK_CHOICE(name, setting_id, first, persistent_key, names, ...) \
    static const struct x70_persistent_stock_choice name = { \
        .setting = (setting_id), .first_key = (first), \
        .key_count = sizeof(names) / sizeof((names)[0]), \
        .settings_key = (persistent_key), .value_names = (names), __VA_ARGS__ }; \
    static int name##_register(void) { \
        return x70_stock_choice_enroll(&name); \
    }
#include "../../selection.c"

int xpp_menu_stock_show(unsigned int setting, unsigned int shown)
{
    return setting == 0x2d3u && shown == 1 ? 0 : -1;
}

static xpp_menu_stock_hidden_fn *choice_filter;
int xpp_menu_stock_filter(unsigned int setting, xpp_menu_stock_hidden_fn *hidden)
{
    choice_filter = hidden;
    return setting == 0x2d3u && hidden ? 0 : -1;
}
int xpp_menu_stock_relayout(unsigned int setting)
{
    return setting == 0x2d3u ? 0 : -1;
}

/* The body without located exposure input: RAW HIGHLIGHT is never offered. */
int raw_highlight_xpp_quality(void) { return 0; }
void raw_highlight_xpp_changed(void) {}
int FM_metering_xpp_record(int enabled) { return enabled; }

static const struct x70_persistent_stock_choice *enrolled_choice;
static int enrollment_result;
static unsigned int stock_key, stock_get_calls, stock_apply_calls, stock_apply_setting, stock_apply_key;
int highlight_custom_setting_snapshot(unsigned int *args);

int x70_stock_choice_enroll(const struct x70_persistent_stock_choice *choice)
{
    enrolled_choice = choice;
    return enrollment_result;
}

unsigned int x70_settings_current_stock(unsigned int setting)
{
    ++stock_get_calls;
    return setting == 0x2d3u ? stock_key : X70_MOD_VALUE_NONE;
}

void x70_settings_apply_stock(unsigned int setting, unsigned int key)
{
    ++stock_apply_calls;
    stock_apply_setting = setting;
    stock_apply_key = key;
    if (setting == 0x2d3u) stock_key = key;
}

static int require(int condition, const char *message)
{
    if (condition) return 0;
    fprintf(stderr, "%s\n", message);
    return 1;
}

static int check_registration(void)
{
    FM_Exposure_offerHighlightPhotometry(true);
    if (require(highlight_xpp_status == 0, "choice enrollment failed")) return 1;
    if (require(choice_filter && choice_filter(6, 5) && !choice_filter(5, 5),
                "unlinked RAW must be hidden while HIGHLIGHT stays offered")) return 1;
    if (require(enrolled_choice == &highlight_choice, "wrong choice was enrolled")) return 1;
    if (require(enrolled_choice->setting == 0x2d3u &&
                enrolled_choice->first_key == 5u &&
                enrolled_choice->key_count == 2u,
                "wrong photometry setting or extra key")) return 1;
    if (require(!strcmp(enrolled_choice->settings_key, "photometry") &&
                !strcmp(enrolled_choice->value_names[0], "highlight"),
                "wrong stable persistence identity")) return 1;
    if (require(enrolled_choice->current && enrolled_choice->apply &&
                enrolled_choice->clear,
                "choice callbacks are missing")) return 1;
    if (require(enrolled_choice->current(enrolled_choice->context) == X70_MOD_VALUE_NONE,
                "unselected choice should remain hidden")) return 1;
    if (require(stock_get_calls == 0,
                "choice display queried stock settings during registration")) return 1;
    if (require(FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_NONE,
                "unselected choice should not set selection flags")) return 1;
    return 0;
}

static int check_callbacks(void)
{
    FM_Exposure_offerHighlightPhotometry(true);
    stock_key = 0;
    enrolled_choice->apply(enrolled_choice->context, 5u);
    if (require(stock_apply_calls == 1 && stock_apply_setting == 0x2d3u &&
                stock_apply_key == 0u,
                "HIGHLIGHT did not apply its declared stock Multi carrier")) return 1;
    if (require(enrolled_choice->current(enrolled_choice->context) == 5u,
                "current did not expose the active extra key")) return 1;
    if (require(FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_HIGHLIGHT &&
                stock_get_calls == 0,
                "active HIGHLIGHT did not set its latch-only selection flag")) return 1;

    stock_key = 1;
    if (require(enrolled_choice->current(enrolled_choice->context) == 5u &&
                FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_HIGHLIGHT &&
                stock_get_calls == 0,
                "active choice queried stock settings before the row callback")) return 1;
    enrolled_choice->clear(enrolled_choice->context, 1u);
    if (require(enrolled_choice->current(enrolled_choice->context) == X70_MOD_VALUE_NONE &&
                FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_NONE,
                "a stock row change did not clear the displayed choice and queue latch")) return 1;
    stock_key = 0;
    if (require(FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_NONE,
                "the stock Multi carrier must not restore a cleared choice")) return 1;

    enrolled_choice->apply(enrolled_choice->context, 5u);
    if (require(FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_HIGHLIGHT,
                "applying HIGHLIGHT did not restore its queue latch")) return 1;

    enrolled_choice->clear(enrolled_choice->context, 2u);
    if (require(enrolled_choice->current(enrolled_choice->context) == X70_MOD_VALUE_NONE &&
                FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_NONE,
                "clear did not disable the extra key")) return 1;
    if (require(stock_apply_calls == 2,
                "clear must leave applying the stock row to the library")) return 1;

    enrolled_choice->apply(enrolled_choice->context, 4u);
    if (require(stock_apply_calls == 2 &&
                enrolled_choice->current(enrolled_choice->context) == X70_MOD_VALUE_NONE,
                "native aggregate key must not select HIGHLIGHT")) return 1;
    if (require(stock_get_calls == 0,
                "selection callbacks must not enter the stock settings getter")) return 1;
    return 0;
}

static int check_custom_restore(void)
{
    unsigned int args[2];
    FM_Exposure_offerHighlightPhotometry(true);
    enrolled_choice->apply(enrolled_choice->context, 5u);

    args[0] = 0x5bu; args[1] = 0x2d4u;
    if (require(highlight_custom_setting_snapshot(args) == 0 &&
                FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_HIGHLIGHT,
                "unrelated custom property cleared HIGHLIGHT or blocked stock")) return 1;
    args[0] = 0x5au; args[1] = 0x2d3u;
    if (require(highlight_custom_setting_snapshot(args) == 0 &&
                FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_HIGHLIGHT,
                "custom-setting save cleared HIGHLIGHT or blocked stock")) return 1;
    args[0] = 0x5bu; args[1] = 0x2d3u;
    if (require(highlight_custom_setting_snapshot(args) == 0 &&
                enrolled_choice->current(enrolled_choice->context) == X70_MOD_VALUE_NONE &&
                FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_NONE && stock_get_calls == 0,
                "C-profile PHOTOMETRY restore did not clear HIGHLIGHT and fall through")) return 1;
    return 0;
}

static int check_enrollment_failure(void)
{
    enrollment_result = -7;
    FM_Exposure_offerHighlightPhotometry(true);
    if (require(highlight_xpp_status == -7,
                "choice enrollment status was not preserved")) return 1;
    if (require(enrolled_choice == &highlight_choice,
                "failed enrollment reported the wrong choice")) return 1;
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    if (!strcmp(argv[1], "registration")) return check_registration();
    if (!strcmp(argv[1], "callbacks")) return check_callbacks();
    if (!strcmp(argv[1], "custom-restore")) return check_custom_restore();
    if (!strcmp(argv[1], "enrollment-failure")) return check_enrollment_failure();
    return 2;
}
