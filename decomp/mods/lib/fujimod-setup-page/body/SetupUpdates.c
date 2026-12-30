/* CHECK FOR UPDATES: where the check stands, then the release, the system
 * versions on the SD card and the download, around the rows that act:
 * CHECK AGAIN, CONNECT WI-FI, DOWNLOAD and RESTART TO UPDATE. On the X-T20
 * a completed download shows the manual SD boot instructions. */
#include "setup_page_parts.h"

#include "Checkmark.h"
#include "Spinner.h"

#define SLOT_SIZE 26u
#define SLOT_LINE 34u

static const Clay_Color SetupUpdates_SUCCESS = {48, 196, 89, 255};

/* The page's rows, in the tree's order. */
enum SetupUpdates_Row {
    SetupUpdates_CHECK_AGAIN,
    SetupUpdates_WIFI,
    SetupUpdates_DOWNLOAD,
#ifndef XPP_TARGET_XT20_211_H
    SetupUpdates_RESTART,
#endif
    SetupUpdates_ROWS,
};

enum SetupUpdates_Icon { SetupUpdates_NO_ICON, SetupUpdates_WAITING, SetupUpdates_DONE };

static void SetupUpdates_status(const char *version, const char *detail,
                                enum SetupUpdates_Icon icon)
{
    const struct Focal_Theme *theme = Focal_theme();
    FOCAL_GROUP("status", .rounded = 1) {
        CLAY(FOCAL_ID("status"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 14,
                       .padding = {0, 0, 26, 26},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER}},
        }) {
            if (icon != SetupUpdates_NO_ICON) CLAY(FOCAL_ID("icon"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(56), CLAY_SIZING_FIXED(56)},
                           .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = icon == SetupUpdates_DONE ? SetupUpdates_SUCCESS : (Clay_Color){0},
                .cornerRadius = CLAY_CORNER_RADIUS(28),
            }) {
                if (icon == SetupUpdates_DONE)
                    FOCAL_CHECKMARK(.text_size = 34, .tone = FOCAL_CHECKMARK_CONTRAST);
                else
                    FOCAL_SPINNER("checking");
            }
            FM_SetupPage_release(version, SETUP_TEXT_CARD);
            FM_SetupPage_text(detail, SETUP_TEXT_DETAIL, theme->group.secondary);
        }
    }
}

/* The release: its version, short commit and date above its notes. */
static void SetupUpdates_release(const struct FM_SetupState *s)
{
    const struct Focal_Theme *theme = Focal_theme();
    FOCAL_GROUP("release") {
        SETUP_CARD("release-card", 16, 18) {
            CLAY(FOCAL_ID("heading"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}},
            }) {
                struct FM_SetupPage_Line line = {0};
                char commit[9] = {0};
                for (unsigned int i = 0; i < sizeof commit - 1 && s->release.commit[i]; ++i)
                    commit[i] = s->release.commit[i];
                FM_SetupPage_release(s->release.version, SETUP_TEXT_CARD);
                SETUP_SPACER("heading-gap");
                FM_SetupPage_put(&line, commit);
                if (commit[0] && s->release.date[0]) FM_SetupPage_put(&line, "  ");
                FM_SetupPage_put(&line, s->release.date);
                FM_SetupPage_onBaseline(line.text, SETUP_TEXT_DETAIL, theme->group.secondary,
                                        FM_SetupPage_releaseBaseline(SETUP_TEXT_CARD));
            }
            CLAY(FOCAL_ID("notes"), {
                .layout = {.layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 6,
                           .padding = {0, 0, 14, 0}},
            }) {
                for (unsigned int i = 0; i < s->note_count; ++i) FOCAL_KEYED(i) {
                    CLAY(FOCAL_ID("note"), {
                        .layout = {.childGap = 14, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                    }) {
                        CLAY(FOCAL_ID("bullet"), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(6), CLAY_SIZING_FIXED(6)}},
                            .backgroundColor = SETUP_WHITE,
                            .cornerRadius = CLAY_CORNER_RADIUS(3),
                        }) {}
                        FM_SetupPage_paragraph(s->notes[i], 24, 30, SETUP_WHITE);
                    }
                }
            }
        }
    }
}

static void SetupUpdates_slotLine(const char *slot, const struct FM_SetupVersion *held)
{
    const struct Focal_Theme *theme = Focal_theme();
    CLAY(FOCAL_ID("slot"), {.layout = {.childGap = 22}}) {
        CLAY(FOCAL_ID("letter"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(18), CLAY_SIZING_FIT(0)}},
        }) {
            FM_SetupPage_text(slot, SLOT_SIZE, SETUP_WHITE);
        }
        if (!held->version[0]) {
            FM_SetupPage_text("none", SLOT_SIZE, theme->group.secondary);
        } else
            FM_SetupPage_text(held->version, SLOT_SIZE, SETUP_WHITE);
    }
}

/* The two system versions the SD card holds. */
static void SetupUpdates_slots(const struct FM_SetupState *s)
{
    const struct Focal_Theme *theme = Focal_theme();
    FOCAL_GROUP("slots") {
        SETUP_CARD("slot-card", 14, 16) {
            CLAY(FOCAL_ID("slots"), {
                .layout = {.layoutDirection = CLAY_TOP_TO_BOTTOM, .padding = {.bottom = 12}},
            }) {
                FOCAL_KEYED("a") SetupUpdates_slotLine("A", &s->slot[0]);
                FOCAL_KEYED("b") SetupUpdates_slotLine("B", &s->slot[1]);
            }
            FM_SetupPage_paragraph("If the update fails to boot, FujiMod reverts to the previous version.",
                                   SLOT_SIZE, SLOT_LINE, theme->group.secondary);
        }
    }
}

static void SetupUpdates_downloading(const struct FM_SetupState *s)
{
    const struct Focal_Theme *theme = Focal_theme();
    uint64_t done = 0;
    const uint64_t total = FM_SetupPage_bytesToDownload(s, &done);
    FOCAL_GROUP("download") {
        SETUP_CARD("download-card", 14, 20) {
            CLAY(FOCAL_ID("numbers"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                           .padding = {0, 0, 0, 12}},
            }) {
                struct FM_SetupPage_Line line = {0};
                FM_SetupPage_text(s->downloading_payload ? "DOWNLOADING" : "PREPARING DOWNLOAD",
                                   SETUP_TEXT_DETAIL, theme->group.secondary);
                if (s->downloading_payload) {
                    SETUP_SPACER("numbers-gap");
                    FM_SetupPage_putMib(&line, done);
                    FM_SetupPage_put(&line, " / ");
                    FM_SetupPage_putMib(&line, total);
                    FM_SetupPage_put(&line, " MiB");
                    FM_SetupPage_text(line.text, SETUP_TEXT_DETAIL, theme->group.secondary);
                }
            }
            if (s->downloading_payload) {
                /* Compute thousandths before converting the 64-bit byte counts. */
                FM_SetupPage_progress(total ? (float)(unsigned int)(done * 1000u / total) / 1000.0f : 0.0f,
                                    SETUP_PROGRESS);
            }
        }
    }
}

#ifdef XPP_TARGET_XT20_211_H
static void SetupUpdates_manualRestart(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    FOCAL_GROUP("manual-restart") {
        SETUP_CARD("manual-restart-card", 14, 16) {
            FM_SetupPage_paragraph("Restart the camera manually to update.",
                                   SLOT_SIZE, SLOT_LINE, SETUP_WHITE);
            FM_SetupPage_paragraph("Turn it off. Hold the front command dial and Delete while turning it back on.",
                                   SLOT_SIZE, SLOT_LINE, theme->group.secondary);
        }
    }
}
#endif

static void SetupUpdates(const struct FM_MenuView *view)
{
    const struct FM_SetupState *s = FM_Setup_state();
    const int connected = s->wifi == FM_SETUP_WIFI_CONNECTED;
    const int idle = s->update == FM_SETUP_UPDATE_IDLE;
    const int failed = s->update == FM_SETUP_UPDATE_FAILED;
    const int checked = s->update == FM_SETUP_UPDATE_UP_TO_DATE;
    const int restarting = s->update == FM_SETUP_UPDATE_RESTARTING;
    const int found = s->update == FM_SETUP_UPDATE_AVAILABLE ||
        s->update == FM_SETUP_UPDATE_DOWNLOADING || s->update == FM_SETUP_UPDATE_DOWNLOADED;
    int index;
    SETUP_PAGE("updates") {
        if (restarting)
            SetupUpdates_status(s->release.version, "restarting", SetupUpdates_WAITING);
        else if (!found)
            SetupUpdates_status(s->build.version,
                !connected && (idle || failed) ? "not connected" :
                failed ? "could not check" : checked ? "up to date" : "checking",
                failed || (!connected && idle) ? SetupUpdates_NO_ICON :
                checked ? SetupUpdates_DONE : SetupUpdates_WAITING);
        FM_SetupPage_slotGroup(FM_Menu_getChildId(view->id, SetupUpdates_CHECK_AGAIN));
        if (connected && s->update_error.failure != FM_SETUP_FAILURE_NONE)
            FM_SetupPage_failureCard(&s->update_error);
        FM_SetupPage_slotGroup(FM_Menu_getChildId(view->id, SetupUpdates_WIFI));
        FM_Menu_slot(FM_Menu_getChildId(view->id, SetupUpdates_DOWNLOAD));
#ifdef XPP_TARGET_XT20_211_H
        if (s->update == FM_SETUP_UPDATE_DOWNLOADED) SetupUpdates_manualRestart();
#else
        FM_Menu_slot(FM_Menu_getChildId(view->id, SetupUpdates_RESTART));
#endif
        if (s->update == FM_SETUP_UPDATE_DOWNLOADING) SetupUpdates_downloading(s);
        if (found) {
            SetupUpdates_release(s);
            SetupUpdates_slots(s);
        }
        for (index = SetupUpdates_ROWS; index < view->node->child_count; ++index)
            FM_SetupPage_slotGroup(FM_Menu_getChildId(view->id, index));
    }
}
FM_MENU_VIEW(SetupUpdates);
