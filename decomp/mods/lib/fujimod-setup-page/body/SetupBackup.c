/* BACK UP INTERNAL DATA: the SD card's complete backups, the card of the
 * next backup with its progress once it starts, and the page's row, BACK
 * UP. A backup starts only from BACK UP. */
#include "setup_page_parts.h"

#include "Checkmark.h"

static const char SetupBackup_NOTE[] =
    "Includes camera settings, custom settings, and unique factory calibration data.";

/* The SD card's complete backups, newest first, and how many more there
 * are than the state lists. */
static void SetupBackup_saved(const struct FM_SetupState *s)
{
    if (!s->backup_count) return;
    FOCAL_SECTION("saved-title", .title = "On the SD card");
    FOCAL_GROUP("saved") {
        for (unsigned int i = 0; i < s->backup_count && i < FM_SETUP_BACKUPS; ++i)
            FOCAL_KEYED(i) FOCAL_GROUP_ROW("saved-row", .label = s->backups[i]);
        if (s->backup_count > FM_SETUP_BACKUPS) {
            struct FM_SetupPage_Line more = {0};
            FM_SetupPage_putUint(&more, s->backup_count - FM_SETUP_BACKUPS);
            FM_SetupPage_put(&more, " more");
            FOCAL_GROUP_ROW("saved-more", .label = more.text, .disabled = 1);
        }
    }
}

extern const char FM_SetupPage_backupDefaultName[] __attribute__((weak));

static void SetupBackup_card(const struct FM_SetupState *s)
{
    const struct Focal_Theme *theme = Focal_theme();
    const int started = s->backup != FM_SETUP_BACKUP_NONE;
    const char *fallback_name = FM_SetupPage_backupDefaultName ?
        FM_SetupPage_backupDefaultName : "";
    const char *name = started && s->backup_name[0] ? s->backup_name
                     : s->backup_next[0] ? s->backup_next : fallback_name;
    FOCAL_GROUP("backup") {
        SETUP_CARD("backup-card", 16, 20) {
            CLAY(FOCAL_ID("name"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                           .childAlignment = {.y = CLAY_ALIGN_Y_BOTTOM}},
            }) {
                FM_SetupPage_text(name, SETUP_TEXT_CARD, SETUP_WHITE);
                SETUP_SPACER("name-gap");
                FM_SetupPage_text("/BACKUP", SETUP_TEXT_DETAIL, theme->group.secondary);
            }
            CLAY(FOCAL_ID("note"), {.layout = {.padding = {0, 0, 10, started ? 16 : 0}}}) {
                FM_SetupPage_paragraph(SetupBackup_NOTE, SETUP_TEXT_DETAIL,
                                       SETUP_TEXT_DETAIL_LINE, theme->group.secondary);
            }
            if (started) {
                CLAY(FOCAL_ID("amount"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                               .padding = {0, 0, 0, 10}},
                }) {
                    SETUP_SPACER("amount-gap");
                    if (s->backup == FM_SETUP_BACKUP_DONE) {
                        FOCAL_CHECKMARK(.text_size = 22, .accent = FOCAL_ACCENT_GREEN);
                    } else if (s->backup == FM_SETUP_BACKUP_FAILED) {
                        FM_SetupPage_text("could not back up", SETUP_TEXT_DETAIL, SETUP_WARNING);
                    } else {
                        struct FM_SetupPage_Line line = {0};
                        FM_SetupPage_putBackupAmount(&line, s);
                        FM_SetupPage_text(line.text, SETUP_TEXT_DETAIL, theme->group.secondary);
                    }
                }
                FM_SetupPage_progress(
                    s->backup_total ? (float)s->backup_done / (float)s->backup_total : 0.0f,
                    SETUP_PROGRESS);
            }
        }
    }
}

static void SetupBackup(const struct FM_MenuView *view)
{
    const struct FM_SetupState *s = FM_Setup_state();
    int index;
    SETUP_PAGE("backup") {
        SetupBackup_saved(s);
        SetupBackup_card(s);
        if (s->backup == FM_SETUP_BACKUP_FAILED) FM_SetupPage_failureCard(&s->backup_error);
        for (index = 0; index < view->node->child_count; ++index)
            FM_Menu_slot(FM_Menu_getChildId(view->id, index));
    }
}
FM_MENU_VIEW(SetupBackup);
