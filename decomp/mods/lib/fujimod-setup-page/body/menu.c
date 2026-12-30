/* FUJIMOD SET-UP as a declared menu (DESIGN.md): its settings and commands
 * as actions, its tree, and the functions the tree names. The views in this
 * directory draw it; everything it shows comes from FM_Setup_state() and
 * the appearance settings. */
#include "fm_action_declare.h"
#include "fm_id.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "fm_setup.h"
#include "focal_ui.h"
#include "fujimod_setup_appearance.h"
#include "setup_page_parts.h"

#if FM_SETUP_PAGE_APPEARANCE
/* ---- Appearance -------------------------------------------------------------- */

/* The swatches of fujimod_setup_palette.h, in its order. */
static const struct FM_ActionChoiceDeclaration FM_SetupPage_swatchChoices[] = {
    {"RED", 0}, {"ORANGE", 1}, {"YELLOW", 2}, {"GREEN", 3},
    {"TEAL", 4}, {"BLUE", 5}, {"INDIGO", 6}, {"PURPLE", 7},
    {"PINK", 8}, {"GRAY", 9}, {"BROWN", 10}, {"WHITE", 11},
};

/* GRAY (-1) and BLACK (-2), the hues, then the muted hues in the same hue
 * order: the cells of BACKGROUND COLOR's bar, top row then bottom row. */
static const struct FM_ActionChoiceDeclaration FM_SetupPage_backgroundChoices[] = {
    {"GRAY", -1}, {"BLACK", -2},
    {"HUE 1", 0}, {"HUE 2", 1}, {"HUE 3", 2}, {"HUE 4", 3},
    {"HUE 5", 4}, {"HUE 6", 5}, {"HUE 7", 6}, {"HUE 8", 7},
    {"HUE 9", 8}, {"HUE 10", 9}, {"HUE 11", 10}, {"HUE 12", 11},
    {"HUE 13", 12}, {"HUE 14", 13}, {"HUE 15", 14}, {"HUE 16", 15},
    {"HUE 17", 16}, {"HUE 18", 17}, {"HUE 19", 18}, {"HUE 20", 19},
    {"HUE 21", 20}, {"HUE 22", 21}, {"HUE 23", 22}, {"HUE 24", 23},
    {"MUTED HUE 1", 24}, {"MUTED HUE 2", 25}, {"MUTED HUE 3", 26}, {"MUTED HUE 4", 27},
    {"MUTED HUE 5", 28}, {"MUTED HUE 6", 29}, {"MUTED HUE 7", 30}, {"MUTED HUE 8", 31},
    {"MUTED HUE 9", 32}, {"MUTED HUE 10", 33}, {"MUTED HUE 11", 34}, {"MUTED HUE 12", 35},
    {"MUTED HUE 13", 36}, {"MUTED HUE 14", 37}, {"MUTED HUE 15", 38}, {"MUTED HUE 16", 39},
    {"MUTED HUE 17", 40}, {"MUTED HUE 18", 41}, {"MUTED HUE 19", 42}, {"MUTED HUE 20", 43},
    {"MUTED HUE 21", 44}, {"MUTED HUE 22", 45}, {"MUTED HUE 23", 46}, {"MUTED HUE 24", 47},
};

/* A color editor shows the option under its cursor while it is open. The
 * preview writes the setting the theme reads, without asking to save it;
 * leaving the editor without an apply writes the value back. */
static volatile int *FM_SetupPage_previewSetting;
static int FM_SetupPage_previewBefore;

static enum FM_Result FM_SetupPage_previewValue(volatile int *setting, int value)
{
    if (!setting) return FM_Result_REJECTED;
    if (FM_SetupPage_previewSetting != setting) {
        FM_SetupPage_previewSetting = setting;
        FM_SetupPage_previewBefore = *setting;
    }
    *setting = value;
    Focal_invalidateCurrent();
    return FM_Result_DONE;
}

static enum FM_Result FM_SetupPage_previewRec(uint32_t item, int value)
{
    (void)item;
    return FM_SetupPage_previewValue(&fujimod_setup_appearance_rec, value);
}

static enum FM_Result FM_SetupPage_previewSetup(uint32_t item, int value)
{
    (void)item;
    return FM_SetupPage_previewValue(&fujimod_setup_appearance_setup, value);
}

static enum FM_Result FM_SetupPage_previewPlay(uint32_t item, int value)
{
    (void)item;
    return FM_SetupPage_previewValue(&fujimod_setup_appearance_play, value);
}

static enum FM_Result FM_SetupPage_previewBackground(uint32_t item, int value)
{
    (void)item;
    return FM_SetupPage_previewValue(&fujimod_setup_appearance_background, value);
}

/* The editor is gone without an apply: the setting goes back. */
static void FM_SetupPage_previewEnd(uint32_t item)
{
    (void)item;
    if (!FM_SetupPage_previewSetting) return;
    *FM_SetupPage_previewSetting = FM_SetupPage_previewBefore;
    FM_SetupPage_previewSetting = 0;
    Focal_invalidateCurrent();
}

/* A kept preview becomes the starting value for the next editor session. */
static void FM_SetupPage_commitPreview(uint32_t item, int value)
{
    (void)item;
    (void)value;
    FM_SetupPage_previewSetting = 0;
}

FM_ACTION(rec_color,
    .label = "REC COLOR",
    .value = &fujimod_setup_appearance_rec,
    FM_CHOICES(FM_SetupPage_swatchChoices),
    .preview = FM_SetupPage_previewRec, .preview_end = FM_SetupPage_previewEnd,
    .changed = FM_SetupPage_commitPreview,
    .settings = &fujimod_setup_appearance_settings);

FM_ACTION(setup_color,
    .label = "SET-UP COLOR",
    .value = &fujimod_setup_appearance_setup,
    FM_CHOICES(FM_SetupPage_swatchChoices),
    .preview = FM_SetupPage_previewSetup, .preview_end = FM_SetupPage_previewEnd,
    .changed = FM_SetupPage_commitPreview,
    .settings = &fujimod_setup_appearance_settings);

FM_ACTION(play_color,
    .label = "PLAY COLOR",
    .value = &fujimod_setup_appearance_play,
    FM_CHOICES(FM_SetupPage_swatchChoices),
    .preview = FM_SetupPage_previewPlay, .preview_end = FM_SetupPage_previewEnd,
    .changed = FM_SetupPage_commitPreview,
    .settings = &fujimod_setup_appearance_settings);

FM_ACTION(background_color,
    .label = "BACKGROUND COLOR",
    .value = &fujimod_setup_appearance_background,
    FM_CHOICES(FM_SetupPage_backgroundChoices),
    .preview = FM_SetupPage_previewBackground, .preview_end = FM_SetupPage_previewEnd,
    .changed = FM_SetupPage_commitPreview,
    .settings = &fujimod_setup_appearance_settings);

#ifdef FM_FOCAL_LOOK
/* THEME and TEXT SIZE of every Focal screen (focalized-ui/fm_look.h). */
static const struct FM_ActionChoiceDeclaration FM_SetupPage_themeChoices[] = {
    {"DEFAULT", 0}, {"FUJI DARK", 1},
};
static const struct FM_ActionChoiceDeclaration FM_SetupPage_textSizeChoices[] = {
    {"SMALL", 0}, {"NORMAL", 1}, {"LARGE", 2},
};

static void FM_SetupPage_lookChanged(uint32_t item, int value)
{
    (void)item;
    (void)value;
    Focal_invalidateCurrent();
}

FM_ACTION(look_theme,
    .label = "THEME",
    .value = &fujimod_setup_appearance_theme,
    FM_CHOICES(FM_SetupPage_themeChoices),
    .changed = FM_SetupPage_lookChanged,
    .settings = &fujimod_setup_appearance_settings);

FM_ACTION(look_text_size,
    .label = "TEXT SIZE",
    .value = &fujimod_setup_appearance_text_size,
    FM_CHOICES(FM_SetupPage_textSizeChoices),
    .changed = FM_SetupPage_lookChanged,
    .settings = &fujimod_setup_appearance_settings);
#endif

#define SETUP_APPEARANCE_GROUP , \
        GROUP(appearance, "APPEARANCE", \
            SETUP_LOOK_ROWS \
            VALUE(rec_color, ITEM_VIEW(Swatch), DETAIL_VIEW(SwatchGrid)), \
            VALUE(setup_color, ITEM_VIEW(Swatch), DETAIL_VIEW(SwatchGrid)), \
            VALUE(play_color, ITEM_VIEW(Swatch), DETAIL_VIEW(SwatchGrid)), \
            VALUE(background_color, ITEM_VIEW(Swatch), DETAIL_VIEW(HueBar)))
#else
#define SETUP_APPEARANCE_GROUP
#endif

#if FM_SETUP_PAGE_JOBS
/* ---- Jobs -------------------------------------------------------------------- */

static void FM_SetupPage_check(uint32_t item)
{
    (void)item;
    if (FM_Setup_check) (void)FM_Setup_check();
}

static void FM_SetupPage_download(uint32_t item)
{
    (void)item;
    if (FM_Setup_download) (void)FM_Setup_download();
}

#ifndef XPP_TARGET_XT20_211_H
static void FM_SetupPage_restart(uint32_t item)
{
    (void)item;
    if (FM_Setup_restart) (void)FM_Setup_restart();
}
#endif

static void FM_SetupPage_search(uint32_t item)
{
    (void)item;
    if (FM_Setup_scan) (void)FM_Setup_scan();
}

/* The pages that start a job when they open, and give it up when they are
 * left: their job's code may unload when the screen is gone. */
void FM_SetupPage_checkOnEnter(void)
{
#ifdef XPP_TARGET_XT20_211_H
    if (FM_Setup_state()->update == FM_SETUP_UPDATE_DOWNLOADED) return;
#endif
    if (FM_Setup_check) (void)FM_Setup_check();
}

void FM_SetupPage_scanOnEnter(void)
{
    if (FM_Setup_scan) (void)FM_Setup_scan();
}

void FM_SetupPage_listBackupsOnEnter(void)
{
    if (FM_Setup_listBackups) (void)FM_Setup_listBackups();
}

/* Back from CONNECT WI-FI on a joined network checks over it. */
void FM_SetupPage_checkJoined(void)
{
    const struct FM_SetupState *s = FM_Setup_state();
    if (s->wifi == FM_SETUP_WIFI_CONNECTED &&
        (s->update == FM_SETUP_UPDATE_IDLE || s->update == FM_SETUP_UPDATE_FAILED))
        FM_SetupPage_checkOnEnter();
}

/* Leaving CHECK FOR UPDATES (or the menu from inside it) ends the updater;
 * CONNECT WI-FI is inside it, so returning from there keeps the network. */
void FM_SetupPage_leaveJobs(void)
{
    if (FM_Setup_cancel) (void)FM_Setup_cancel();
    if (FM_Setup_closeUpdates) FM_Setup_closeUpdates();
}

/* `item` is the network's place in the list, from 1. A saved or open
 * network joins at once; one that needs a password asks for it first. */
static void FM_SetupPage_join(uint32_t item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    const struct FM_SetupNetwork *network;
    if (!item || item > s->network_count || !FM_Setup_join) return;
    network = &s->networks[item - 1u];
    if (network->secured && !network->saved) (void)FM_Setup_askPassword(network->ssid);
    else (void)FM_Setup_join(network->ssid, 0);
}

/* MANUAL and AUTOMATIC write the internal flash, so each asks first; the
 * question (SetupBoot) opens on CANCEL. */
static enum FM_SetupBoot FM_SetupPage_bootAsked = FM_SETUP_BOOT_UNKNOWN;

static int FM_SetupPage_bootIdle(void)
{
    const struct FM_SetupState *state = FM_Setup_state();
    return (state->boot_job == FM_SETUP_BOOT_IDLE || state->boot_job == FM_SETUP_BOOT_FAILED) &&
           state->backup != FM_SETUP_BACKUP_RUNNING;
}

/* A boot block no attempt wrote (FM_Setup_retryBoot): TRY AGAIN or GIVE UP,
 * and giving up asks once more. BACK and a dismissal count as GIVE UP, so
 * the kept bytes go only on OK to that question. */
static unsigned char FM_SetupPage_givingUp;

enum FM_SetupPage_Unwritten FM_SetupPage_unwritten(void)
{
    if (!FM_Setup_retryBoot || FM_Setup_state()->boot_unwritten != FM_SETUP_UNWRITTEN_ASKING)
        return FM_SETUP_PAGE_WRITTEN;
    return FM_SetupPage_givingUp ? FM_SETUP_PAGE_GIVE_UP : FM_SETUP_PAGE_TRY_AGAIN;
}

void FM_SetupPage_answerUnwritten(int accepted)
{
    const enum FM_SetupPage_Unwritten asked = FM_SetupPage_unwritten();
    FM_SetupPage_givingUp = asked == FM_SETUP_PAGE_TRY_AGAIN && !accepted;
    if (asked == FM_SETUP_PAGE_TRY_AGAIN && accepted) (void)FM_Setup_retryBoot();
    else if (asked == FM_SETUP_PAGE_GIVE_UP && accepted) FM_Setup_giveUpBoot();
    Focal_invalidateCurrent();
}

static void FM_SetupPage_askBoot(enum FM_SetupBoot boot)
{
    if (!FM_Setup_setBoot || !FM_SetupPage_bootIdle() || FM_Setup_state()->boot_unwritten) return;
    FM_SetupPage_bootAsked = boot;
    Focal_invalidateCurrent();
}

enum FM_SetupBoot FM_SetupPage_bootQuestion(void)
{
    return FM_SetupPage_bootAsked;
}

void FM_SetupPage_answerBoot(int accepted)
{
    const enum FM_SetupBoot boot = FM_SetupPage_bootAsked;
    FM_SetupPage_bootAsked = FM_SETUP_BOOT_UNKNOWN;
    if (accepted && boot != FM_SETUP_BOOT_UNKNOWN && FM_SetupPage_bootIdle())
        (void)FM_Setup_setBoot(boot);
    Focal_invalidateCurrent();
}

static void FM_SetupPage_bootManual(uint32_t item)
{
    (void)item;
    FM_SetupPage_askBoot(FM_SETUP_BOOT_MANUAL);
}

/* AUTOMATIC backs up internal data, then installs the bootloader. */
static void FM_SetupPage_bootAutomatic(uint32_t item)
{
    (void)item;
    FM_SetupPage_askBoot(FM_SETUP_BOOT_AUTOMATIC);
}

static void FM_SetupPage_startBackup(uint32_t item)
{
    (void)item;
    if (FM_Setup_backup) (void)FM_Setup_backup();
}

FM_ACTION(setup_check_again, .label = "CHECK AGAIN", .run = FM_SetupPage_check);
FM_ACTION(setup_download, .label = "DOWNLOAD", .run = FM_SetupPage_download);
#ifndef XPP_TARGET_XT20_211_H
FM_ACTION(setup_restart, .label = "RESTART TO UPDATE", .run = FM_SetupPage_restart);
#define SETUP_RESTART_ROW , COMMAND(setup_restart, STATUS(FM_SetupPage_restartStatus), ITEM_VIEW(SetupButton))
#else
#define SETUP_RESTART_ROW
#endif
FM_ACTION(setup_search_again, .label = "SEARCH AGAIN", .run = FM_SetupPage_search);
FM_ACTION(setup_join, .label = "JOIN", .run = FM_SetupPage_join);
FM_ACTION(setup_boot_manual, .label = "MANUAL", .run = FM_SetupPage_bootManual);
FM_ACTION(setup_boot_automatic, .label = "AUTOMATIC", .run = FM_SetupPage_bootAutomatic);
FM_ACTION(setup_start_backup, .label = "BACK UP", .run = FM_SetupPage_startBackup);
#endif

/* ---- The tree ---------------------------------------------------------------- */

void FM_SetupPage_refreshBoot(void)
{
#if FM_SETUP_PAGE_JOBS
    FM_SetupPage_bootAsked = FM_SETUP_BOOT_UNKNOWN;
#endif
    if (FM_Setup_refreshBoot) FM_Setup_refreshBoot();
}

#ifdef FM_XPP_NATIVE_FOCAL_MENU
static int setup_active;
int Focal_Setup_active(void) { return setup_active; }
void FM_SetupPage_enter(void)
{
    setup_active = 1;
    FM_SetupPage_refreshBoot();
}
void FM_SetupPage_leave(void) { setup_active = 0; }
#define SETUP_LIFECYCLE ENTER(FM_SetupPage_enter), LEAVE(FM_SetupPage_leave),
#else
#define SETUP_LIFECYCLE ENTER(FM_SetupPage_refreshBoot),
#endif

#if FM_SETUP_PAGE_JOBS
#define SETUP_UPDATES_PAGE , \
            PAGE(updates, "CHECK FOR UPDATES", STATUS(FM_SetupPage_updatesStatus), \
                ENTER(FM_SetupPage_checkOnEnter), LEAVE(FM_SetupPage_leaveJobs), \
                ITEM_VIEW(SetupUpdatesRow), DETAIL_VIEW(SetupUpdates), \
                COMMAND(setup_check_again, STATUS(FM_SetupPage_checkAgainStatus)), \
                PAGE(wifi, "CONNECT WI-FI", TEXT(FM_SetupPage_wifiText), \
                    STATUS(FM_SetupPage_wifiStatus), \
                    ENTER(FM_SetupPage_scanOnEnter), LEAVE(FM_SetupPage_checkJoined), \
                    ITEM_VIEW(SetupWifiRow), DETAIL_VIEW(SetupWifi), \
                    ROWS(FM_SetupPage_networkCount, FM_SetupPage_networkNode), \
                    COMMAND(setup_search_again, STATUS(FM_SetupPage_searchStatus), \
                        ITEM_VIEW(SetupSearchRow))), \
                COMMAND(setup_download, STATUS(FM_SetupPage_downloadStatus), \
                    ITEM_VIEW(SetupDownload)) \
                SETUP_RESTART_ROW)
#define SETUP_BACKUP_PAGE , \
        PAGE(backup, "BACK UP INTERNAL DATA", STATUS(FM_SetupPage_backupStatus), \
            ENTER(FM_SetupPage_listBackupsOnEnter), \
            DETAIL_VIEW(SetupBackup), \
            COMMAND(setup_start_backup, STATUS(FM_SetupPage_startBackupStatus), \
                ITEM_VIEW(SetupButton)))
#else
#define SETUP_UPDATES_PAGE
#define SETUP_BACKUP_PAGE
#endif

/* BOOT SETUP sits on this page on every body. The X-T20's legacy row under
 * DEV TOOLS (sd-autostart) is hidden from the Focal menu while this group is
 * shown; both drive the same FM_Setup_setBoot job and its warning state.
 * Without the page's own jobs the group is empty: the mod that has BOOT SETUP
 * on such a body attaches its rows there. */
#if !FM_SETUP_PAGE_JOBS
#define SETUP_BOOT_GROUP , \
        GROUP(boot)
#else
#define SETUP_BOOT_GROUP , \
        GROUP(boot, STATUS(FM_SetupPage_bootStatus), \
            INFO(boot_setup, "BOOT SETUP", FM_SetupPage_bootText, \
                STATUS(FM_SetupPage_bootStatus), ITEM_VIEW(SetupBootSummary)), \
            PAGE(change, "CHANGE", STATUS(FM_SetupPage_bootStatus), \
                ENTER(FM_SetupPage_refreshBoot), DETAIL_VIEW(SetupBoot), \
                COMMAND(setup_boot_manual, STATUS(FM_SetupPage_manualStatus), \
                    ITEM_VIEW(SetupBootChoice)), \
                COMMAND(setup_boot_automatic, STATUS(FM_SetupPage_automaticStatus), \
                    ITEM_VIEW(SetupBootChoice)), \
                LINK(fujimod_setup.backup)))
#endif

#ifdef FM_XT20_STOCK_MENU
#define SETUP_DEV_TOOLS , PAGE(dev_tools, "DEV TOOLS")
#else
#define SETUP_DEV_TOOLS
#endif

#ifdef FM_FOCAL_LOOK
#define SETUP_LOOK_ROWS VALUE(look_theme), VALUE(look_text_size),
#else
#define SETUP_LOOK_ROWS
#endif

FM_MENU(fujimod_setup,
    PAGE("FUJIMOD SET-UP", SETUP_LIFECYCLE DETAIL_VIEW(MenuSections),
        GROUP(build, ITEM_VIEW(FactGrid),
            INFO(firmware, "FIRMWARE", FM_SetupPage_firmwareText, ITEM_VIEW(FactCell)),
            PAGE(mods, "MODS", TEXT(FM_SetupPage_modsText),
                ITEM_VIEW(FactCell), DETAIL_VIEW(SetupMods)),
            INFO(built, "BUILT", FM_SetupPage_builtText, ITEM_VIEW(FactCell)),
            INFO(commit, "COMMIT", FM_SetupPage_commitText, ITEM_VIEW(FactCell))
            SETUP_UPDATES_PAGE)
        SETUP_BOOT_GROUP
        SETUP_BACKUP_PAGE
        SETUP_APPEARANCE_GROUP
        SETUP_DEV_TOOLS));
FM_MENU_ATTACH(fujimod_setup, IN(setup), ORDER(1));

/* ---- Text -------------------------------------------------------------------- */

static void FM_SetupPage_append(struct FM_Text *out, const char *text)
{
    unsigned int at = 0;
    while (out->utf8[at]) ++at;
    while (*text && at + 1u < sizeof out->utf8) out->utf8[at++] = *text++;
    out->utf8[at] = 0;
}

static void FM_SetupPage_appendUint(struct FM_Text *out, uint32_t value)
{
    char digits[11];
    unsigned int n = sizeof digits - 1u;
    digits[n] = 0;
    do { digits[--n] = (char)('0' + value % 10u); value /= 10u; } while (value);
    FM_SetupPage_append(out, &digits[n]);
}

static void FM_SetupPage_setText(struct FM_Text *out, const char *text)
{
    out->resource = 0;
    out->utf8[0] = 0;
    FM_SetupPage_append(out, text);
}

/* The body and the stock firmware the build runs on: "X70 1.10". */
void FM_SetupPage_firmwareText(struct FM_Text *out)
{
    const struct FM_SetupState *s = FM_Setup_state();
    FM_SetupPage_setText(out, s->body);
    FM_SetupPage_append(out, " ");
    FM_SetupPage_append(out, s->firmware);
}

/* The mods linked into the build, of those requested for it: "31/32". */
void FM_SetupPage_modsText(struct FM_Text *out)
{
    const struct FM_SetupState *s = FM_Setup_state();
    FM_SetupPage_setText(out, "");
    FM_SetupPage_appendUint(out, s->mods_available);
    FM_SetupPage_append(out, "/");
    FM_SetupPage_appendUint(out, s->mod_count);
}

void FM_SetupPage_builtText(struct FM_Text *out)
{
    FM_SetupPage_setText(out, FM_Setup_state()->build.date);
}

void FM_SetupPage_commitText(struct FM_Text *out)
{
    FM_SetupPage_setText(out, FM_Setup_state()->build.commit);
}

void FM_SetupPage_wifiText(struct FM_Text *out)
{
    FM_SetupPage_setText(out, FM_Setup_state()->wifi == FM_SETUP_WIFI_CONNECTED ?
                              FM_N("CONNECTED") : "");
}

void FM_SetupPage_bootText(struct FM_Text *out)
{
    const enum FM_SetupBoot boot = FM_Setup_state()->boot;
    FM_SetupPage_setText(out, boot == FM_SETUP_BOOT_AUTOMATIC ?
                              FM_N("AUTOMATIC") : boot == FM_SETUP_BOOT_MANUAL ? FM_N("MANUAL") : "");
}

/* ---- Status ------------------------------------------------------------------ */

static enum FM_MenuStatus FM_SetupPage_shown(int shown)
{
    return shown ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

enum FM_MenuStatus FM_SetupPage_updatesStatus(void)
{
    return FM_SetupPage_shown(FM_Setup_hasUpdates());
}

/* CHECK FOR UPDATES offers the network while there is none to check over,
 * and after a check failed. */
enum FM_MenuStatus FM_SetupPage_wifiStatus(void)
{
    const struct FM_SetupState *s = FM_Setup_state();
    return FM_SetupPage_shown(s->update == FM_SETUP_UPDATE_FAILED ||
        (s->update == FM_SETUP_UPDATE_IDLE && s->wifi != FM_SETUP_WIFI_CONNECTED));
}

enum FM_MenuStatus FM_SetupPage_checkAgainStatus(void)
{
    const struct FM_SetupState *s = FM_Setup_state();
    return FM_SetupPage_shown(s->update == FM_SETUP_UPDATE_UP_TO_DATE ||
        (s->update == FM_SETUP_UPDATE_FAILED && s->wifi == FM_SETUP_WIFI_CONNECTED));
}

enum FM_MenuStatus FM_SetupPage_downloadStatus(void)
{
    return FM_SetupPage_shown(FM_Setup_state()->update == FM_SETUP_UPDATE_AVAILABLE);
}

#ifndef XPP_TARGET_XT20_211_H
enum FM_MenuStatus FM_SetupPage_restartStatus(void)
{
    return FM_SetupPage_shown(FM_Setup_state()->update == FM_SETUP_UPDATE_DOWNLOADED);
}
#endif

/* SEARCH AGAIN appears once the search is over. */
enum FM_MenuStatus FM_SetupPage_searchStatus(void)
{
    return FM_SetupPage_shown(FM_Setup_state()->wifi != FM_SETUP_WIFI_SCANNING);
}

enum FM_MenuStatus FM_SetupPage_bootStatus(void)
{
    return FM_SetupPage_shown(FM_Setup_hasBootSetup());
}

static int FM_SetupPage_bootBusy(const struct FM_SetupState *state)
{
    return state->boot_job != FM_SETUP_BOOT_IDLE && state->boot_job != FM_SETUP_BOOT_FAILED;
}

/* Preserve focus on the choice running the job. The published boot mode
 * remains the mode it is changing from until the job finishes. */
static enum FM_MenuStatus FM_SetupPage_bootChoiceStatus(enum FM_SetupBoot choice)
{
    const struct FM_SetupState *state = FM_Setup_state();
    if (state->boot_unwritten) return FM_MenuStatus_DISABLED;
    if (FM_SetupPage_bootBusy(state))
        return choice == state->boot ? FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
    return state->backup == FM_SETUP_BACKUP_RUNNING ? FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
}

enum FM_MenuStatus FM_SetupPage_manualStatus(void)
{
    return FM_SetupPage_bootChoiceStatus(FM_SETUP_BOOT_MANUAL);
}

enum FM_MenuStatus FM_SetupPage_automaticStatus(void)
{
    return FM_SetupPage_bootChoiceStatus(FM_SETUP_BOOT_AUTOMATIC);
}

enum FM_MenuStatus FM_SetupPage_backupStatus(void)
{
    if (!FM_Setup_hasBackup()) return FM_MenuStatus_HIDDEN;
    return FM_SetupPage_bootBusy(FM_Setup_state()) || FM_Setup_state()->boot_unwritten ?
           FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
}

enum FM_MenuStatus FM_SetupPage_startBackupStatus(void)
{
    return FM_SetupPage_shown(FM_Setup_state()->backup != FM_SETUP_BACKUP_RUNNING);
}

#if FM_SETUP_PAGE_JOBS
/* ---- CONNECT WI-FI's networks -------------------------------------------------- */

int FM_SetupPage_networkCount(uint32_t parent)
{
    return parent ? 0 : FM_Setup_state()->network_count;
}

/* A network is a command that joins it; its handle is its place in the
 * list, from 1. */
void FM_SetupPage_networkNode(uint32_t item, struct FM_MenuNode *out)
{
    const struct FM_SetupState *s = FM_Setup_state();
    out->kind = FM_MenuKind_COMMAND;
    out->action = FM_Id_make(FM_ACTION_setup_join, 0);
    out->item_view = FM_VIEW_SetupNetwork;
    if (item && item <= s->network_count)
        FM_SetupPage_setText(&out->label, s->networks[item - 1u].ssid);
}
#endif
