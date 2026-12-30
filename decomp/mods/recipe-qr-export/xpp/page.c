#include "page.h"
#include "../share.h"
#include "fm_mod_declarations.h"
#include "fm_qr_grid.h"
#include "fm_work.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "Image.h"
#include "KeyActionRow.h"
#include "recipe_share.h"
#include "TitleBar.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_qrcode.h"
#include "x70mod.h"

enum export_stage { IDLE, WAITING, READY, FAILED, CLOSING };

struct bundle_scratch {
    char scratch_json[FM_RECIPE_SHARE_BUNDLE_JSON_CAPACITY];
    uint8_t scratch_comp[FM_RECIPE_SHARE_MAX_COMPRESSED];
    char url[FM_RECIPE_SHARE_MAX_URL_CHARS + 1];
    uint8_t qr_tmp[qrcodegen_BUFFER_LEN_MAX];
};

/* Transitions run on the UI task. The page's source (card_source.c, or xp4/current.c) opens it and
 * presents one document; until then it owns whatever it reads into, and a page closed meanwhile stays
 * in CLOSING. The renderer can retain the finished pixels for a texture upload. */
static X70_SHARED volatile enum export_stage FM_RecipeQr_stage;
static X70_SHARED volatile unsigned int readers;
static X70_SHARED uint32_t *pixels;
static X70_SHARED unsigned int revision;
static unsigned int side, source_pending;
static enum FM_RecipeQrMissing missing;

static void post_retire(void);
FM_WORK_DEFINE(retire_work, post_retire, FM_PHASE_OVERLAYS);

static enum export_stage current_stage(void)
{
    return __atomic_load_n(&FM_RecipeQr_stage, __ATOMIC_ACQUIRE);
}

static void publish_stage(enum export_stage stage)
{
    __atomic_store_n(&FM_RecipeQr_stage, stage, __ATOMIC_RELEASE);
}

/* A closed page's pixels go once the source is done and no texture upload holds them. */
static void retire(void)
{
    if (current_stage() != CLOSING || source_pending || READ(readers)) return;
    x70_free(pixels);
    pixels = 0;
    missing = FM_RECIPE_QR_WHOLE;
    publish_stage(IDLE);
}

static void post_retire(void)
{
    if (x70_menu_post(retire)) (void)FM_Work_scheduleAfter(&retire_work, 20);
}

int FM_RecipeQr_open(void)
{
    if (current_stage() != IDLE) return 0;
    ++revision;
    source_pending = 1;
    missing = FM_RECIPE_QR_WHOLE;
    publish_stage(WAITING);
    FM_FocalHost_redraw();
    return 1;
}

static int encode_bundle_qr(const char *recipe_json, int recipe_len,
                            const char *film_json, int film_len,
                            uint8_t output[FM_RECIPE_QR_CAPACITY])
{
    struct bundle_scratch *scratch = x70_malloc(sizeof *scratch);
    int ok = 0;
    if (!scratch) return 0;
    int url_len = FM_RecipeShare_encodeBundle(
        recipe_json, (size_t)recipe_len, film_json, (size_t)film_len,
        scratch->url, sizeof scratch->url,
        scratch->scratch_json, sizeof scratch->scratch_json,
        scratch->scratch_comp, sizeof scratch->scratch_comp);
    if (url_len > 0) {
        ok = qrcodegen_encodeText(scratch->url, scratch->qr_tmp, output,
                                  qrcodegen_Ecc_MEDIUM,
                                  qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
                                  qrcodegen_Mask_AUTO, true);
    }
    x70_free(scratch);
    return ok;
}

void FM_RecipeQr_presentBundle(char *json, int length,
                               const char *film_json, int film_len,
                               enum FM_RecipeQrMissing missing_part)
{
    if (!source_pending) return;
    source_pending = 0;
    if (current_stage() != WAITING) {
        retire();
        return;
    }
    missing = missing_part;
    if (json && length > 0 && length <= FM_RECIPE_QR_MAX_JSON_BYTES) {
        uint8_t *qr = x70_malloc(FM_RECIPE_QR_CAPACITY);
        int encoded = 0;
        if (qr) {
            if (film_json && film_len > 0 && missing == FM_RECIPE_QR_WHOLE) {
                encoded = encode_bundle_qr(json, length, film_json, film_len, qr);
                if (!encoded) missing = FM_RECIPE_QR_NO_FILM;   /* the recipe alone, then */
            }
            if (!encoded)
                encoded = FM_RecipeQr_encode(json, length, qr);
            if (encoded) {
                side = FM_QrGrid_size(qr) + 2 * FM_QR_QUIET_MODULES;
                pixels = x70_malloc(side * side * sizeof *pixels);
                if (pixels) FM_QrGrid_pixels(qr, pixels);
            }
        }
        x70_free(qr);
    }
    publish_stage(pixels ? READY : FAILED);
    FM_FocalHost_redraw();
}

void FM_RecipeQr_present(char *json, int length)
{
    FM_RecipeQr_presentBundle(json, length, 0, 0, FM_RECIPE_QR_WHOLE);
}

int FM_RecipeQr_visible(void)
{
    const enum export_stage current = current_stage();
    return current == WAITING || current == READY || current == FAILED;
}

void FM_RecipeQr_close(void)
{
    if (!FM_RecipeQr_visible()) return;
    /* A renderer that could still see READY registers its pin before
     * retire can observe an empty reader count. */
    __atomic_exchange_n(&FM_RecipeQr_stage, CLOSING, __ATOMIC_ACQ_REL);
    retire();
    FM_FocalHost_redraw();
}

static void release_image(void)
{
    if (__sync_sub_and_fetch(&readers, 1) == 0 && current_stage() == CLOSING)
        post_retire();
}

static int acquire_image(const struct Focal_LayerGLImage *image)
{
    __sync_add_and_fetch(&readers, 1);
    if (current_stage() == READY && image->revision == READ(revision) &&
        image->pixels == READ(pixels)) return 1;
    release_image();
    return 0;
}

static void back(void *context, unsigned int index)
{
    (void)context;
    (void)index;
    FM_RecipeQr_close();
}

void FM_RecipeQr_screen(void)
{
    static const struct Focal_LayerGLImageLease lease = {
        .acquire = acquire_image, .release = release_image,
    };
    static const struct Focal_FooterHint hint = {
        .glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "BACK",
    };
    static const struct Focal_KeyActionRowDelegate delegate = {.selected = back};
    FOCAL_COMPONENT(RecipeQrScreen) {
        const struct Focal_Theme *theme = Focal_theme();
        const enum export_stage current = current_stage();
        struct Focal_TitleBarProps title = {.accent = FOCAL_ACCENT_BLUE};
        Focal_textSet(&title.title, "QR CODE");
        CLAY(FOCAL_ID("recipe-qr-page"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = theme->background,
        }) {
            Focal_TitleBar(title);
            CLAY(FOCAL_ID("recipe-qr-body"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM,
                           .childGap = 6,
                           .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            }) {
                if (current == READY) {
                    const struct Focal_LayerGLImage bitmap = {
                        .pixels = pixels, .width = side, .height = side, .pitch = side,
                        .revision = revision, .lease = &lease, .fit_pixels = 1,
                    };
                    Focal_Image(FOCAL_ID("recipe-qr-bitmap"), &bitmap);
                    const enum FM_RecipeQrMissing part = READ(missing);
                    if (part != FM_RECIPE_QR_WHOLE) {
                        CLAY_TEXT(part == FM_RECIPE_QR_NO_FILM ? CLAY_STRING("FILM NOT IN QR") : CLAY_STRING("EXTERNAL LUT NOT IN QR"),
                                  CLAY_TEXT_CONFIG({.fontSize = theme->text_size,
                                                    .textColor = theme->text}));
                    }
                } else if (current == FAILED) {
                    CLAY_TEXT(CLAY_STRING("CANNOT SHOW QR CODE"),
                              CLAY_TEXT_CONFIG({.fontSize = theme->text_size, .textColor = theme->text}));
                }
            }
            FOCAL_KEY_ACTION_ROW(.hints = &hint, .count = 1,
                .placement = FOCAL_KEY_ACTION_FOOTER, .anchor = FOCAL_ID("recipe-qr-page").id,
                .delegate = &delegate);
        }
    }
}
