#include "fm_work.h"
#include "api.h"
#include "x70_lifetime.h"
#include "Custom.h"
#include "fm_cardio_events.h"
#include "fm_extension.h"
#include "fm_menu_events.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "share.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "../lib/qrcode/include/fm_qr_grid.h"
#include "../recipes/recipes.h"

#include <string.h>

#define RECIPE_READ_BYTES ((RECIPES_TEXT_SIZE + 31) & ~31)
#define LOADER FM_EXTENSION_RECIPE_QR_EXPORT

enum export_stage { START, READING, PACK, READY, FAILED };

struct export_page {
    char file[13];
    unsigned char folder;
    unsigned int serial;
};

static X70_SHARED struct export_page active;
static X70_SHARED unsigned int next_serial;
static X70_SHARED volatile int closed;
static X70_SHARED volatile enum export_stage qr_export_stage;
static X70_SHARED uint8_t *recipe_qr_bitmap;
static X70_SHARED volatile unsigned int qr_readers;
static X70_SHARED struct FM_CardioJob job;
static void *read_storage;
static char *json;
static int drawer;

static void run(void);
FM_WORK_DEFINE(export_work, run, FM_PHASE_OVERLAYS);

static void publish(enum export_stage value)
{
    __sync_lock_test_and_set(&qr_export_stage, value);
    FM_MenuChanged_emit();
}

static void clear(void)
{
    if (READ(qr_readers)) return;
    x70_free(recipe_qr_bitmap);
    recipe_qr_bitmap = 0;
    x70_free(read_storage);
    read_storage = 0;
    json = 0;
    __sync_lock_test_and_set(&active.serial, 0);
    FM_MenuChanged_emit();
}

static void run(void)
{
    const struct FM_RecipeQrExport *extension;
    if (!READ(active.serial)) return;
    if (READ(closed)) {
        if (read_storage && (READ(job.state) == FM_CARDIO_BUSY || FM_Cardio_transferPending())) return;
        if (READ(qr_export_stage) == PACK) {
            FM_Extension_release(LOADER);
            __sync_lock_test_and_set(&qr_export_stage, FAILED);
        }
        clear();
        return;
    }
    switch (READ(qr_export_stage)) {
    case START:
        if (!FM_Cardio_ready()) { publish(FAILED); return; }
        if (FM_Cardio_busy()) return;
        read_storage = x70_malloc(RECIPE_READ_BYTES + 31);
        if (!read_storage) { publish(FAILED); return; }
        json = (char *)(((uintptr_t)read_storage + 31) & ~(uintptr_t)31);
        if (FM_Cardio_read(&job, active.folder ? "FUJIMOD\\RECIPES" : "FUJIMOD\\CSETTING",
                            active.file, json, RECIPE_READ_BYTES)) {
            publish(FAILED);
            return;
        }
        __sync_lock_test_and_set(&qr_export_stage, READING);
        (void)FM_Work_schedule(&export_work);
        return;
    case READING:
        if (READ(job.state) == FM_CARDIO_BUSY) return;
        if (READ(job.state) != FM_CARDIO_DONE || job.length <= 0 ||
            job.length >= RECIPES_TEXT_SIZE || FM_Extension_acquire(LOADER) < 0) {
            publish(FAILED);
            return;
        }
        __sync_lock_test_and_set(&qr_export_stage, PACK);
        (void)FM_Work_schedule(&export_work);
        return;
    case PACK:
        extension = FM_Extension_exports(LOADER);
        if (extension || FM_extensionState().status[LOADER] == FM_EXTENSION_FAILED) {
            int result;
            recipe_qr_bitmap = extension ? x70_malloc(FM_RECIPE_QR_CAPACITY) : 0;
            result = recipe_qr_bitmap && extension->encode(json, job.length, recipe_qr_bitmap);
            FM_Extension_release(LOADER);
            x70_free(read_storage);
            read_storage = 0;
            json = 0;
            publish(result ? READY : FAILED);
        }
        return;
    default:
        return;
    }
}

static void card_done(const struct FM_CardJobCompleted *event)
{
    (void)event;
    if (READ(active.serial))
        (void)FM_Work_schedule(&export_work);
}
FM_ON(FM_CardJobCompleted, card_done);

static void extension_changed(void)
{
    if (READ(active.serial) && READ(qr_export_stage) == PACK)
        (void)FM_Work_schedule(&export_work);
}
FM_ON(FM_ExtensionChanged, extension_changed);

static void leave(void *raw)
{
    const struct export_page *page = raw;
    if (page->serial && page->serial == READ(active.serial)) {
        __sync_lock_test_and_set(&closed, 1);
        (void)FM_Work_schedule(&export_work);
    }
}

static void back(void *context)
{
    struct Focal_Event event = {.kind = FOCAL_BACK, .time_ms = Focal_nowMs()};
    (void)context;
    (void)Focal_dispatchCurrent(&event);
}

void FM_RecipeQr_releaseModules(void)
{
    if (__sync_sub_and_fetch(&qr_readers, 1) == 0 && READ(closed))
        (void)FM_Work_schedule(&export_work);
}

const uint8_t *FM_RecipeQr_acquireModules(unsigned int serial)
{
    __sync_add_and_fetch(&qr_readers, 1);
    if (!READ(closed) && READ(qr_export_stage) == READY && serial == READ(active.serial))
        return recipe_qr_bitmap;
    FM_RecipeQr_releaseModules();
    return 0;
}

static void instructions(const struct Focal_Theme *theme, int width)
{
    Clay_TextElementConfig text = {
        .fontSize = theme->text_size, .textColor = theme->text,
        .wrapMode = CLAY_TEXT_WRAP_WORDS,
    };

    CLAY(FOCAL_ID("instructions"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_GROW(0)},
                   .padding = {12, 12, 0, 0}, .childGap = 8,
                   .layoutDirection = CLAY_TOP_TO_BOTTOM,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}}
    }) {
        CLAY_TEXT(CLAY_STRING("USE: DRIVE > QR CODE SCANNER"), text);
        CLAY_TEXT(CLAY_STRING("MORE: fujimod.com/qr"), text);
    }
}

static void RecipeQrPage(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(RecipeQrPage) {
        const struct Focal_Theme *theme = Focal_theme();
        struct export_page *page = FOCAL_STATE(struct export_page);
        const int index = Recipes_rowSetting(FM_Id_item(view->id));
        const struct recipes_file *file = recipes_catalog_file(index);
        const uint8_t *modules;
        int module_count = 0;
        struct Focal_Row title = {0};

        if (page && !page->serial && !READ(active.serial) && file) {
            memcpy(active.file, file->file, sizeof active.file);
            active.folder = file->folder;
            closed = 0;
            qr_export_stage = START;
            page->serial = ++next_serial;
            __sync_lock_test_and_set(&active.serial, page->serial);
            Focal_onCleanup(page, leave);
            (void)FM_Work_schedule(&export_work);
        }
        modules = page && page->serial ? FM_RecipeQr_acquireModules(page->serial) : 0;
        if (modules) {
            module_count = FM_QrGrid_size(modules);
            FM_RecipeQr_releaseModules();
        }
        Focal_textSet(&title.label, "QR CODE");
        CLAY(FOCAL_ID("page"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = theme->background
        }) {
            CLAY(FOCAL_ID("title"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->title_height)},
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = theme->background
            }) {
                FOCAL_FULL_PAGE_TITLE(.title = &title,
                                      .appearance = FOCAL_TITLE_APPEARANCE_FULL_PAGE);
            }
            FOCAL_BACK_BUTTON(.on_back = back);
            if (module_count) {
                Clay_Dimensions screen = Focal_screenSize();
                int width = (int)(screen.width < screen.height ? screen.width : screen.height);
                struct FM_QrGrid grid = FM_QrGrid_fit(module_count, width, (int)screen.height,
                                                     FM_QR_QUIET_MODULES);
                int side = grid.side + 2 * FM_QR_QUIET_MODULES * grid.scale;
                int left = (int)screen.width - side;
                if (left > 2 * 12) instructions(theme, left);
                /* Let the QR use the full display height, even over the title. */
                CLAY(FOCAL_ID("qr-panel"), {
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                 .offset = {screen.width - width, 0}, .zIndex = 1}
                }) {
                    Focal_Custom(FOCAL_ID("qr"), drawer, page->serial, 0,
                                 width, screen.height);
                }
            } else if (page && page->serial && READ(qr_export_stage) == FAILED) {
                CLAY(FOCAL_ID("error"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}}
                }) {
                    CLAY_TEXT(CLAY_STRING("CANNOT SHOW QR CODE"),
                              CLAY_TEXT_CONFIG({.fontSize = 24, .textColor = theme->text}));
                }
            }
        }
    }
}
FM_MENU_VIEW(RecipeQrPage);

static int available(void)
{
    return drawer > 0;
}

static const struct recipes_page_action show_qr = {
    .label = "SHOW QR CODE",
    .available = available,
    .tree_view = FM_VIEW_RecipeQrPage
};

static void boot(void)
{
    drawer = FM_RecipeQr_registerDrawer();
    if (drawer > 0) (void)recipes_page_action_register(&show_qr);
}
FM_ON(FM_BootScreenOn, boot);
