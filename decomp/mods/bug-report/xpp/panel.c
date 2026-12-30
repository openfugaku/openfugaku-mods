/* Stock OSD objects over the existing DEVELOPER SETTING page. */
#include "fm_camera_state.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "fm_log.h"
#include "x70_json.h"
#include "x70_osd_image.h"
#include "x70_qrcode.h"
#include "fm_qr_grid.h"
#include "x70_screen_overlay.h"
#include "fm_bitmap_font.h"
#include "../link_url.h"
#include "port.h"

enum { REPORT_QR_VERSION = 10, REPORT_QR_MAX = 17 + 4 * REPORT_QR_VERSION };
enum { REPORT_PANEL_WIDTH = 720, REPORT_PANEL_HEIGHT = 480, QR_AREA = 384 };
enum { KEY_BACK = 9 };

X70_SHARED volatile unsigned int report_visible, report_loading, report_loading_presented;
static unsigned int FM_qr_side, FM_qr_revision;
static volatile unsigned int FM_focal_report;
static unsigned int FM_back_taken;
extern volatile unsigned char menu_open;
extern void FM_XppFocal_reportChanged(void) __attribute__((weak));

int FM_ReportMenuOpen(void)
{
    int mode = FM_CameraState_mode();
    /* Focal can host DEVELOPER SETTING over the stock shooting menu in REC. */
    return FM_CameraState_setupMode(mode) ||
        (mode == FM_CAMERA_STATE_REC && FM_focal_report && menu_open == 1);
}

void FM_ReportHostInFocal(void)
{
    FM_focal_report = 1;
}

static void FM_ReportRedraw(void)
{
    if (FM_focal_report && FM_XppFocal_reportChanged &&
        !x70_menu_post(FM_XppFocal_reportChanged)) return;
    x70_menu_redraw();
}
static unsigned char FM_qr[qrcodegen_BUFFER_LEN_FOR_VERSION(REPORT_QR_VERSION)];
static unsigned char FM_qr_work[qrcodegen_BUFFER_LEN_FOR_VERSION(REPORT_QR_VERSION)];
static report_link_t FM_link;
static char FM_link_json[160];

/* Stock image submission reads these exact objects via the native copy. */
const unsigned int FM_report_black[] = {0x000000ffu, 0x000000ffu, 0x000000ffu, 0x000000ffu};
#if defined(FM_XT20_BULK_REGION)
uint32_t FM_report_qr_pixels[(REPORT_QR_MAX + 8) * (REPORT_QR_MAX + 8)] X70_DATA_REGION_BULK(FM_report_qr_pixels);
#else
uint32_t FM_report_qr_pixels[(REPORT_QR_MAX + 8) * (REPORT_QR_MAX + 8)];
#endif

enum FM_ReportLabel {
    FM_TITLE, FM_SAVING, FM_SCAN, FM_BACK, FM_NO_SD_CARD, FM_LOCKED,
    FM_FULL, FM_ERROR, FM_LABEL_COUNT
};
/* Each label has a stable pixel buffer sized for its exact rendered width. */
#define FM_REPORT_LABELS(LABEL) \
    LABEL(FM_TITLE, "BUG REPORT") \
    LABEL(FM_SAVING, "SAVING...") \
    LABEL(FM_SCAN, "SCAN QR CODE") \
    LABEL(FM_BACK, "DISP/BACK") \
    LABEL(FM_NO_SD_CARD, "NO SD CARD") \
    LABEL(FM_LOCKED, "PROTECTED CARD") \
    LABEL(FM_FULL, "SD CARD FULL") \
    LABEL(FM_ERROR, "WRITE ERROR")

struct {
#define LABEL(id, text) unsigned int id[(sizeof(text) - 1) * 6 * FM_BITMAP_FONT_ROWS];
    FM_REPORT_LABELS(LABEL)
#undef LABEL
}
#if defined(FM_XT20_BULK_REGION)
FM_report_label_pixels X70_DATA_REGION_BULK(FM_report_label_pixels);
#else
FM_report_label_pixels;
#endif

static const struct {
    const char *text;
    unsigned int *pixels;
    unsigned int width;
} FM_labels[FM_LABEL_COUNT] = {
#define LABEL(id, text) [id] = {text, FM_report_label_pixels.id, (sizeof(text) - 1) * 6},
    FM_REPORT_LABELS(LABEL)
#undef LABEL
};
#undef FM_REPORT_LABELS

static void FM_ReportPrepareLabels(void)
{
    unsigned int i;
    for (i = 0; i < FM_LABEL_COUNT; ++i) {
        unsigned int x, y, width = FM_labels[i].width;
        for (x = 0; x < width; ++x) {
            const unsigned char *rows = FM_bitmapFontRows(FM_labels[i].text[x / 6]);
            for (y = 0; y < FM_BITMAP_FONT_ROWS; ++y) {
                int ink = x % 6 < 5 && (rows[y] & (1u << (4 - x % 6)));
                FM_labels[i].pixels[y * width + x] = ink ? 0xffffffffu : 0x000000ffu;
            }
        }
    }
}

static void FM_ReportLabel(enum FM_ReportLabel label, int y)
{
    unsigned int width = FM_labels[label].width;
    x70_osd_image_in_group(X70_SCREEN_FOREGROUND_GROUP, 36, y,
        FM_labels[label].pixels, width, FM_BITMAP_FONT_ROWS, width,
        3 * width, 3 * FM_BITMAP_FONT_ROWS);
}

static void FM_ReportDraw(void)
{
    unsigned int side = FM_qr_side;
    x70_osd_image_in_group(X70_SCREEN_FOREGROUND_GROUP, 0, 0, FM_report_black,
                          2, 2, 2, REPORT_PANEL_WIDTH, REPORT_PANEL_HEIGHT);
    FM_ReportLabel(FM_TITLE, 36);
    if (report_loading) {
        FM_ReportLabel(FM_SAVING, 220);
        report_loading_presented = 1;
    } else if (side) {
        unsigned int drawn_side = side * (QR_AREA / side);
        x70_osd_image_in_group(X70_SCREEN_FOREGROUND_GROUP,
            310 + (QR_AREA - drawn_side) / 2, (REPORT_PANEL_HEIGHT - drawn_side) / 2,
            (const unsigned int *)(const void *)FM_report_qr_pixels,
            side, side, side, drawn_side, drawn_side);
        FM_ReportLabel(FM_SCAN, 220);
    } else {
        enum FM_ReportLabel message = FM_ERROR;
        if (report_error == FM_REPORT_NO_SD_CARD) message = FM_NO_SD_CARD;
        if (report_error == FM_REPORT_SD_CARD_LOCKED) message = FM_LOCKED;
        if (report_error == FM_REPORT_SD_CARD_FULL) message = FM_FULL;
        FM_ReportLabel(message, 220);
    }
    if (!report_loading) FM_ReportLabel(FM_BACK, 422);
}

static int FM_ReportVisible(void)
{
    return __atomic_load_n(&report_visible, __ATOMIC_ACQUIRE) != 0 &&
        FM_ReportMenuOpen();
}

static int FM_ReportNativeVisible(void)
{
    return !FM_focal_report && FM_ReportVisible();
}

int FM_ReportFocalActive(void)
{
    return FM_focal_report && FM_ReportVisible();
}

int FM_ReportFocalInputOwned(void)
{
    return FM_ReportFocalActive() || (FM_focal_report && FM_back_taken);
}

void FM_ReportFocalClose(void)
{
    if (FM_ReportFocalActive() && !report_loading) report_ui_close();
}

void FM_ReportFocalStatus(char *text, unsigned int length)
{
    struct x70_json_writer writer = X70_JSON_WRITER(text, length);
    if (report_loading) {
        x70_json_text(&writer, "WRITING...");
        report_loading_presented = 1;
    } else if (report_phase == REPORT_DONE) {
        const char *filename = report_path;
        const char *cursor;
        for (cursor = report_path; *cursor; ++cursor)
            if (*cursor == '\\' || *cursor == '/') filename = cursor + 1;
        x70_json_text(&writer, "SAVED ");
        x70_json_text(&writer, filename);
    } else {
        x70_json_text(&writer, "WRITE ERROR ");
        x70_json_int(&writer, report_error);
    }
    (void)x70_json_finish(&writer);
}

const uint32_t *FM_ReportFocalQr(unsigned int *side, unsigned int *revision)
{
    *side = report_loading ? 0 : FM_qr_side;
    *revision = FM_qr_revision;
    return *side ? FM_report_qr_pixels : 0;
}

int report_ui_loading(void)
{
    FM_qr_side = 0;
    report_loading_presented = 0;
    report_loading = 1;
    __atomic_store_n(&report_visible, 1, __ATOMIC_RELEASE);
    FM_ReportRedraw();
    return 1;
}

void report_ui_progress(void) {}

void report_ui_ready(void)
{
    unsigned int side = 0;
    if (report_phase == REPORT_DONE &&
        report_link_url(&FM_link, FM_link_json, sizeof FM_link_json, 0, 0, report_url, REPORT_URL_BYTES) &&
        qrcodegen_encodeText(report_url, FM_qr_work, FM_qr, qrcodegen_Ecc_MEDIUM,
                             1, REPORT_QR_VERSION, qrcodegen_Mask_AUTO, true)) {
        side = FM_QrGrid_size(FM_qr) + 2 * FM_QR_QUIET_MODULES;
        FM_QrGrid_pixels(FM_qr, FM_report_qr_pixels);
    }
    if (!FM_ReportMenuOpen()) {
        report_loading = 0;
        report_ui_close();
        return;
    }
    FM_qr_side = side;
    ++FM_qr_revision;
    report_loading = 0;
    __atomic_store_n(&report_visible, 1, __ATOMIC_RELEASE);
    FM_ReportRedraw();
}

void report_ui_close(void)
{
    __atomic_store_n(&report_visible, 0, __ATOMIC_RELEASE);
    report_phase = REPORT_IDLE;
    FM_ReportRedraw();
    if (!FM_back_taken) FM_focal_report = 0;
}

static int FM_ReportInput(unsigned int code, unsigned int argument, unsigned int phase)
{
    if (code < 0x40 && phase == X70_MENU_KEY_PRESS)
        FM_LOG(BugReport_NativeInput, 0, code, argument);
    if (code == KEY_BACK && phase != X70_MENU_KEY_PRESS && FM_back_taken) {
        if (phase == X70_MENU_KEY_RELEASE) {
            FM_back_taken = 0;
            if (!report_visible) FM_focal_report = 0;
        }
        return 1;
    }
    if (!FM_ReportVisible())
        return report_phase == REPORT_REQUESTED && code < X70_MENU_KEY_NOTIFICATION_MIN;
    if (code == KEY_BACK && phase == X70_MENU_KEY_PRESS) {
        FM_back_taken = 1;
        if (!report_loading) report_ui_close();
    }
    return code < X70_MENU_KEY_NOTIFICATION_MIN;
}

int FM_ReportPanelInit(void)
{
    int result;
    FM_ReportPrepareLabels();
    result = x70_screen_overlay_register_foreground(FM_ReportDraw, FM_ReportNativeVisible);
    if (result) return result;
    return FM_Input_keyFilterRegister(FM_ReportInput);
}
