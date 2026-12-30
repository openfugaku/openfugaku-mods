/* Present the native REC focus-area controller over live view. */
#include "focus_area.h"

#include "api.h"
#include "direct_actions.h"
#include "fm_focal_host_frame.h"
#include "fm_menu_declarations.h"
#include "focal_components.h"
#include "host_settings.h"
#include "menu_observation.h"
#include "session_internal.h"
#include "session_platform.h"
#include "target_facts.generated.h"
#include "ui/record/ui_input_settings.h"
#include "x70_menu.h"
#include "x70mod.h"
#include <string.h>

enum focus_phase { FOCUS_IDLE, FOCUS_QUEUED, FOCUS_REQUESTED, FOCUS_STARTING, FOCUS_EDITING };

struct focus_area_view {
    short origin_x, origin_y, step_x, step_y;
    signed char column, row;
    unsigned char radius, columns, rows, zone_x, zone_y;
};
static X70_SHARED struct {
    enum focus_phase phase;
    unsigned int revision;
    unsigned int deadline;
    FM_FocalMark launch_revision;
    int shortcut_request;
    struct focus_area_view view;
} focus_area;

extern int ui_record_control_dispatch_candidate(void);
extern void ui_request_execution_89(void);
extern void ui_request_execution_8e(void);
extern void ui_set_execution(int id, int first, int second, int third, int fourth);

int Focalized_focusAreaPending(void)
{
    return READ(focus_area.phase) >= FOCUS_REQUESTED;
}

int Focalized_focusAreaUsesNativeKeys(void)
{
    return READ(focus_area.phase) >= FOCUS_STARTING;
}

unsigned int Focalized_focusAreaRevision(void)
{
    return READ(focus_area.revision);
}

static void focus_area_go(enum focus_phase next)
{
    WRITE(focus_area.phase, next);
    WRITE(focus_area.revision, focus_area.revision + 1u);
    FM_FocalHost_changed();
}

static void begin_focus_area(int shortcut_request)
{
    focus_area.shortcut_request = shortcut_request;
    focus_area.deadline = FM_FocalHost_timestampMs() + 2000u;
    focus_area_go(FOCUS_REQUESTED);
    focus_area.launch_revision = FM_FocalHost_requestedMark();
}

int Focalized_focusAreaBegin(void)
{
    if (!stock_screen_session || !Focalized_sessionAppOpen() || READ(focus_area.phase) != FOCUS_IDLE)
        return 0;
    begin_focus_area(0);
    return 1;
}

static void open_focus_shortcut(void)
{
    struct Focalized_AppOpening place;
    if (Focalized_SessionState() == FOCALIZED_SESSION_CLOSED &&
        Focalized_sessionStockFocus() == FOCALIZED_INPUT_SHOOTING &&
        !Focalized_sessionStockPrimePlace(&place) &&
        !Focalized_sessionOpenAt(place, Focalized_sessionStockOpeningRoot(), 0)) {
        begin_focus_area(focus_area.shortcut_request);
        return;
    }
    WRITE(focus_area.phase, FOCUS_IDLE);
}

/* Fuji has already checked focus mode, assignment and availability when it
 * calls one of these two request wrappers from the shooting display. */
static void focus_area_request(int id, int first, int second, int third, int fourth)
{
    if (!Focalized_replacesStockMenu() || FM_FocalHost_failed() ||
        Focalized_SessionState() != FOCALIZED_SESSION_CLOSED ||
        Focalized_sessionStockFocus() != FOCALIZED_INPUT_SHOOTING) {
        ui_set_execution(id, first, second, third, fourth);
        return;
    }
    if (!__sync_bool_compare_and_swap(&focus_area.phase, FOCUS_IDLE, FOCUS_QUEUED)) return;
    focus_area.shortcut_request = id;
    if (x70_menu_post(open_focus_shortcut)) WRITE(focus_area.phase, FOCUS_IDLE);
}
FM_HOOK_CALL(ui_request_execution_89, ui_set_execution, 1, focus_area_request);
FM_HOOK_CALL(ui_request_execution_8e, ui_set_execution, 1, focus_area_request);

static void finish_focus_area(void)
{
    focus_area_go(FOCUS_IDLE);
    Focalized_sessionClose.stock = FOCALIZED_CLOSE_LEAVE_STOCK;
    Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
}

static void read_focus_area(enum Focalized_StockPage page)
{
    int (*position_x)(int) = (int (*)(int))FOCALIZED_FOCUS_GRID_X;
    int (*position_y)(int) = (int (*)(int))FOCALIZED_FOCUS_GRID_Y;
    const int wide = page == FOCALIZED_STOCK_PAGE_FOCUS_AREA_ZONE_TRACK;
    const unsigned int mode = READ(ui_input_settings.focus_mode);
    const int zone = mode == 3 || mode == 7;
    struct focus_area_view view = {0};
    view.origin_x = position_x(0);
    view.origin_y = position_y(0);
    view.step_x = position_x(1) - view.origin_x;
    view.step_y = position_y(1) - view.origin_y;
    view.column = READ(ui_input_settings.af_area_x_signed);
    view.row = READ(ui_input_settings.af_area_y_signed);
    view.radius = READ(ui_input_settings.area_ranging_rate);
    view.columns = wide ? 11 : 7;
    view.rows = 7;
    if (zone) {
        view.zone_x = READ(ui_input_settings.af_area_size_x);
        view.zone_y = READ(ui_input_settings.af_area_size_y);
    }
    if (READ(focus_area.phase) == FOCUS_STARTING ||
        memcmp(&focus_area.view, &view, sizeof view) != 0) {
        focus_area.view = view;
        focus_area_go(FOCUS_EDITING);
    }
}

void Focalized_focusAreaTick(void)
{
    const enum focus_phase phase = READ(focus_area.phase);
    if (phase < FOCUS_REQUESTED) return;
    if (!Focalized_sessionAppOpen()) {
        focus_area_go(FOCUS_IDLE);
        return;
    }
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (phase == FOCUS_REQUESTED && !FM_FocalHost_keysHeld() &&
        state.screen == FOCALIZED_STOCK_SHOOTING) {
        if (focus_area.shortcut_request) {
            if (Focalized_SessionState() == FOCALIZED_SESSION_OPEN &&
                FM_FocalHost_presentedSince(focus_area.launch_revision)) {
                ui_set_execution(focus_area.shortcut_request, 0, 0, 0, 0);
                (void)ui_record_control_dispatch_candidate();
                focus_area_go(FOCUS_STARTING);
                return;
            }
        } else {
            int result = Focalized_directOpen(FOCALIZED_DIRECT_OPENING_FOCUS_AREA);
            focus_area_go(result == FOCALIZED_DIRECT_DONE ? FOCUS_STARTING : FOCUS_IDLE);
            return;
        }
    }
    if (phase >= FOCUS_STARTING && Focalized_focusAreaPage(state.page)) {
        read_focus_area(state.page);
        return;
    }
    if (phase == FOCUS_EDITING && state.screen != FOCALIZED_STOCK_MODE_CHANGING) {
        /* Fuji has left the area controller. Its shooting display resumes now. */
        finish_focus_area();
        return;
    }
    if (phase < FOCUS_EDITING &&
        (int)(FM_FocalHost_timestampMs() - focus_area.deadline) >= 0) {
        if (focus_area.shortcut_request) finish_focus_area();
        else focus_area_go(FOCUS_IDLE);
        return;
    }
    FM_FocalHost_wait(1);
    FM_FocalHost_schedule();
}

void Focalized_focusAreaDraw(void)
{
    static const char title[] = "FOCUS AREA";
    static const struct Focal_FooterHint hints[] = {
        {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "CENTER"},
        {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SET"},
    };
    const struct focus_area_view *view = &focus_area.view;
    const int editing = READ(focus_area.phase) == FOCUS_EDITING;
    const Clay_Dimensions screen = Focal_screenSize();
    /* Fuji's coordinate routines return pixel positions in the 720×480
     * preview space. Focal's layout can run on another-sized surface. */
    const float scale_x = screen.width / 720.0f;
    const float scale_y = screen.height / 480.0f;
    const float center_x = view->origin_x * scale_x;
    const float center_y = view->origin_y * scale_y;
    const float step_x = view->step_x * scale_x;
    const float step_y = view->step_y * scale_y;
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_ElementId area = FOCAL_ID("focus-area");
    struct Focal_Row header = {0};
    Focal_textSet(&header.label, title);
    Focalized_MenuObservation_tabs(0, 0, 0, 0);
    Focalized_MenuObservation_beginRows(FM_Id_make(FM_MENU_focalized_focus_area, 0), 0, 0);
    Focalized_MenuObservation_endRows(FM_MENU_NONE, -1);
    Focalized_MenuObservation_columns(0);
    Focalized_MenuObservation_title(title);

    CLAY(area, {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        FOCAL_FULL_PAGE_TITLE(.title = &header, .appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
        if (editing) {
            const float gap_x = step_x < 0 ? -step_x : step_x;
            const float gap_y = step_y < 0 ? -step_y : step_y;
            const float mark = gap_x * 0.10f;
            const int x0 = view->columns / 2, y0 = view->rows / 2;
            const float fraction = 0.40f + 0.10f * (view->radius > 4 ? 4 : view->radius);
            const float width = gap_x * (view->zone_x ? view->zone_x - 0.22f : fraction);
            const float height = gap_y * (view->zone_y ? view->zone_y - 0.22f : fraction);
            for (int y = -y0; y <= y0; ++y) {
                for (int x = -x0; x <= x0; ++x) {
                    CLAY(Focal_idIndexed(area.id, CLAY_STRING("point"),
                                          (unsigned int)((y + y0) * view->columns + x + x0)), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(mark), CLAY_SIZING_FIXED(mark)}},
                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                            .offset = {center_x + x * step_x, center_y + y * step_y},
                            .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER}},
                        .backgroundColor = {255, 255, 255, 150},
                    }) {}
                }
            }
            CLAY(FOCAL_ID("selected"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                    .offset = {center_x + view->column * step_x, center_y + view->row * step_y},
                    .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER}},
                .border = {.color = theme->text, .width = CLAY_BORDER_ALL(2)},
            }) {}
            FOCAL_KEY_ACTION_ROW(.hints = hints, .count = sizeof hints / sizeof(*hints),
                                .placement = FOCAL_KEY_ACTION_BAR, .anchor = area.id);
        }
    }
    Focalized_MenuObservation_title(title);
}
