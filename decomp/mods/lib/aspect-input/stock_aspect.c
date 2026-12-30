/* X-E5: a still's proportion runs on stock's own aspect path. An added ratio takes a stock code of
 * its own, whose tables, lists, popup and bright frame the parts under picture-shape/xp5 give. */
#include "fm_stock_picture_aspect.h"
#include "fm_aspect_artwork.h"
#include "fm_event.h"
#include "fm_feature_events.h"
#include "fm_menu_stock.h"
#include "fm_menu_xp5.h"
#include "fm_stock_aspect.h"
#include "fm_stock_display_xp5_item.h"
#include "fm_tasks.h"
#include "fm_uilib_artwork.h"
#include "fm_xp5_aspect_access.h"
#include "fm_xp5_aspect_bright_frame.h"
#include "fm_xp5_aspect_geometry.h"
#include "fm_xp5_aspect_lists.h"
#include "fm_xp5_aspect_popup.h"
#include "fm_xp5_aspect_tables.h"
#include "request.h"
#include "x70_settings.h"

static const struct FM_StockAspectOwner *owner;

struct FM_AspectSelectionState {
    uint32_t listed, caller;
};
volatile struct FM_AspectSelectionState FM_AspectSelection_state;

/* A ratio applied in movie mode that stills have not taken yet. */
static bool stills_pending;
/* Set while the mod's own apply runs, stock's nested requests included. */
static bool own_apply;
/* The highlighted row of an IMAGE SIZE list, saved only when the list keeps it. */
static struct FM_AspectHold list_hold;
/* The feature as last seen, to tell when it is shown again. */
static bool was_hidden;

/* The owner's selection; false while it selects none (its feature is hidden). */
static bool selected(unsigned short ratio[2])
{
    return owner && owner->selected(ratio) && ratio[0] && ratio[1];
}

static bool hidden(void)
{
    unsigned short ratio[2];
    return !selected(ratio);
}

/* Whether the selection is a ratio stock does not offer. */
static bool added(unsigned short ratio[2])
{
    return selected(ratio) && FM_Xp5Aspect_native(ratio) < 0;
}

/* The code of the selection when stock offers it, else -1. */
static int offered_code(void)
{
    unsigned short ratio[2];
    return selected(ratio) ? FM_Xp5Aspect_native(ratio) : -1;
}

/* A row picked in stock's list is the selection, whatever it is. A list that can
 * be backed out of holds it until it is left. */
static void pick_row(uint32_t code, const unsigned short stock_ratio[2])
{
    ++FM_AspectSelection_state.listed;
    if (FM_Xp5AspectLists_inSizeChooser()) {
        list_hold = (struct FM_AspectHold){true, code};
    } else {
        list_hold.held = false;
        owner->chosen(stock_ratio[0], stock_ratio[1]);
    }
}

/* Stock is leaving a list; it has not yet put a discarded value back. */
static void list_left(const struct fm_menu_node *list, bool confirmed)
{
    if (!FM_Xp5AspectLists_isSizeChooser(list) || !FM_Aspect_release(&list_hold, confirmed))
        return;
    const unsigned short *stock_ratio = FM_Xp5Aspect_ratioForCode(list_hold.code);
    if (owner && stock_ratio)
        owner->chosen(stock_ratio[0], stock_ratio[1]);
}

/* Stills were given another code than stock asked for, as for a ratio left over
 * from movie mode. Stock's still setting holds the one it asked for, so store the
 * code once stock's switch to stills has finished: a full apply inside that switch
 * returned the camera to movie mode in the emulator. */
static void store_stills_on_ui(void *context)
{
    (void)context;
    if (FM_Xp5Aspect_isMovie())
        return;
    FM_Xp5Aspect_storeStock();
    stills_pending = false;
}

static void apply_added_ratio(const struct FM_StockAspectApply *aspect)
{
    unsigned short ratio[2];
    unsigned int requested = aspect->requested;
    const unsigned short *stock_ratio = FM_Xp5Aspect_ratioForCode(requested);
    if (!owner)
        return;
    if (hidden()) {
        /* A custom setting or a movie-mode start can still ask for these. */
        uint32_t stock = FM_Aspect_hiddenCode(requested);
        if (stock != requested) {
            *aspect->code = stock;
            FM_Tasks_onUi(store_stills_on_ui, 0);
        }
        return;
    }
    FM_AspectSelection_state.caller = (uint32_t)aspect->caller;
    /* The code in use is still the previous one here. */
    bool pick = FM_Aspect_isPick(FM_Xp5Aspect_isListCaller(aspect->caller), requested,
                                 FM_Xp5Aspect_activeCode());
    if (pick && stock_ratio)
        pick_row(requested, stock_ratio);
    bool saved_added = added(ratio);
    int offered = offered_code();
    const struct FM_AspectRequest request = {
        .requested = requested,
        .saved_code = saved_added ? FM_Xp5Aspect_code(ratio)
                                  : offered >= 0 ? (uint32_t)offered : FM_STOCK_ASPECT_3_2,
        .saved_added = saved_added,
        .list = pick,
        .held = FM_Aspect_holds(&list_hold, requested),
        .own = own_apply,
        .movie = FM_Xp5Aspect_isMovie(),
    };
    /* An offered ratio stays pending through stock's switch to stills. */
    if (stills_pending && !saved_added && !request.movie)
        FM_Tasks_onUi(store_stills_on_ui, 0);
    if (FM_Aspect_useSaved(&request, &stills_pending)) {
        /* Without its sizes a code would take an empty picture: keep stock's.
         * An offered ratio's code has its own. */
        if (!saved_added || FM_Xp5Aspect_prepare(ratio, request.saved_code)) {
            *aspect->code = request.saved_code;
            if (saved_added && requested != request.saved_code && !own_apply)
                FM_Tasks_onUi(store_stills_on_ui, 0);
            return;
        }
        stills_pending = false;
    }
    /* 65:24 and 7:6 reach stock as their own codes, which ship without sizes. */
    if (requested == FM_STOCK_ASPECT_65_24 || requested == FM_STOCK_ASPECT_7_6)
        FM_Xp5Aspect_prepare(stock_ratio, requested);
}

/* Prepare the stock tables before either deferred installer runs. */
static void on_stock_aspect_apply(const struct FM_StockAspectApply *aspect)
{
    apply_added_ratio(aspect);
    FM_Xp5AspectPopup_tryHooks();
    FM_Xp5AspectBrightFrame_tryHooks();
}
FM_ON(FM_StockAspectApply, on_stock_aspect_apply);

static void apply(const unsigned short ratio[2])
{
    const int offered = FM_Xp5Aspect_native(ratio);
    stills_pending = FM_Xp5Aspect_isMovie();
    list_hold.held = false;
    own_apply = true;
    FM_Xp5Aspect_applyStock(offered >= 0 ? (uint32_t)offered : FM_STOCK_ASPECT_3_2);
    own_apply = false;
}

static void reapply(void)
{
    unsigned short ratio[2];
    if (selected(ratio))
        apply(ratio);
}

bool FM_StockPictureAspect_offered(void) { return true; }

enum FM_StockAspectHolder FM_StockPictureAspect_holder(uint16_t width, uint16_t height)
{
    (void)width; (void)height;
    return FM_StockAspectHolder_SELECTION;
}

bool FM_StockPictureAspect_set(uint16_t width, uint16_t height)
{
    apply((const unsigned short[]){width, height});
    return true;
}

void FM_StockPictureAspect_applied(uint16_t ratio[2])
{
    unsigned short saved[2];
    const uint32_t active = FM_Xp5Aspect_activeCode();
    const bool saved_added = added(saved);
    const unsigned short *applied = FM_Xp5Aspect_ratioForCode(active);
    if (FM_Aspect_showsSaved(active, stills_pending, FM_Aspect_holds(&list_hold, active), saved_added,
                             saved_added ? FM_Xp5Aspect_code(saved) : 0) ||
        (!applied && selected(saved)))
        applied = saved;
    ratio[0] = applied ? applied[0] : 3;
    ratio[1] = applied ? applied[1] : 2;
}

void FM_StockPictureAspect_bind(const struct FM_StockAspectOwner *selection) { owner = selection; }

static void fill_size_table(void *context)
{
    (void)context;
    if (!hidden())
        FM_Xp5Aspect_fillSizes();
}

/* Hidden, stock keeps no 65:24 or 7:6; shown again, the SD card's ratio
 * returns. Other changes to the hidden set leave the ratio in use. */
static void follow_feature(void *context)
{
    bool hide = hidden();
    bool shown = was_hidden && !hide;
    bool movie = FM_Xp5Aspect_isMovie();
    uint32_t active = FM_Xp5Aspect_activeCode();
    (void)context;
    if (!owner)
        return;
    was_hidden = hide;
    if (hide) {
        list_hold.held = false;
        stills_pending = false;
        if (FM_Aspect_hiddenApplies(active, movie))
            FM_Xp5Aspect_applyStock(FM_Aspect_hiddenCode(active));
    } else if (shown) {
        FM_Xp5Aspect_fillSizes();
        if (movie)
            stills_pending = true;
        else
            reapply();
    }
}

/* The sender may hold locks. */
static void features_changed(void)
{
    FM_Tasks_onUi(follow_feature, 0);
}
FM_ON(FM_FeaturesChanged, features_changed);

/* The selection is read after stock first applied its setting. */
static void apply_saved_ratio(void *context)
{
    unsigned short ratio[2];
    (void)context;
    if (hidden()) {
        follow_feature(0);
        return;
    }
    bool saved_added = added(ratio);
    bool movie = FM_Xp5Aspect_isMovie();
    /* A start in movie mode: stills take the selection when the user goes there.
     * The code they hold cannot be read until then. */
    if (movie)
        stills_pending = true;
    if (FM_Aspect_reapplyAtStart(FM_Xp5Aspect_activeCode(), saved_added, movie))
        reapply();
}

/* The saved ratio is known once the first read of the settings document finished. */
static void settings_read(void)
{
    FM_Tasks_onUi(fill_size_table, 0);
    FM_Tasks_onUi(apply_saved_ratio, 0);
}
FM_ON(FM_SettingsRead, settings_read);

static bool visible(void)
{
    return !hidden();
}

static bool replace_artwork(enum FM_Xp5AspectListSurface surface, unsigned int row, unsigned int id)
{
    static const enum FM_AspectArtworkSurface artwork[] = {
        [FM_XP5_ASPECT_LIST_FN] = FM_ASPECT_ARTWORK_FN,
        [FM_XP5_ASPECT_LIST_POPUP] = FM_ASPECT_ARTWORK_POPUP,
        [FM_XP5_ASPECT_LIST_TILE] = FM_ASPECT_ARTWORK_TILE,
        [FM_XP5_ASPECT_LIST_VALUE] = FM_ASPECT_ARTWORK_VALUE,
    };
    const struct FM_AspectArtwork *own = FM_AspectArtwork_surface(artwork[surface]);
    const struct FM_UilibArtwork picture = {own->width, own->height, 1, own->blobs[row]};
    return FM_UilibArtwork_replace(id, &picture);
}

static bool copy_popup_size(const struct FM_Xp5AspectSize *row, struct FM_Xp5AspectPopupSize *out)
{
    if (!row)
        return false;
    *out = (struct FM_Xp5AspectPopupSize){row->size, row->aspect, row->width, row->height};
    return true;
}

static bool popup_size_for_key(uint32_t key, struct FM_Xp5AspectPopupSize *out)
{
    return copy_popup_size(FM_Xp5Aspect_sizeForKey(key), out);
}

static bool popup_base_size(unsigned int size, struct FM_Xp5AspectPopupSize *out)
{
    return copy_popup_size(FM_Xp5Aspect_baseSize(size), out);
}

static bool popup_read_ui(struct FM_Xp5AspectPopupUi *out)
{
    struct FM_Xp5AspectUi ui;
    if (!FM_Xp5Aspect_readUi(&ui))
        return false;
    *out = (struct FM_Xp5AspectPopupUi){ui.size, ui.aspect, ui.quality, ui.flag, ui.bank};
    return true;
}

static uint32_t popup_frame_count(const struct FM_Xp5AspectPopupUi *ui, uint32_t size, uint32_t aspect)
{
    const struct FM_Xp5AspectUi state = {
        .size = ui->size, .aspect = ui->aspect, .quality = ui->quality,
        .flag = ui->flag, .bank = ui->bank,
    };
    return FM_Xp5Aspect_frameCount(&state, size, aspect);
}

extern void uilib_draw_widget(struct FM_StockDisplayXp5Item *item);

static void draw_line(uint16_t left, uint16_t top, uint16_t width, uint16_t height)
{
    const struct FM_StockDisplayXp5Color white = {50, 255, 255, 255};
    struct FM_StockDisplayXp5Item item;
    FM_StockDisplayXp5_box(&item, left, top, width, height, white);
    uilib_draw_widget(&item);
}

static void install_stock_aspect(void)
{
    static const struct FM_MenuStockExtension menu = {.list_left = list_left};
    static const struct FM_Xp5AspectPopupServices popup = {
        .visible = visible,
        .size_for_key = popup_size_for_key,
        .base_size = popup_base_size,
        .crop = FM_Xp5Aspect_crop,
        .highlighted_key = FM_Xp5Aspect_highlightedKey,
        .visible_key = FM_Xp5Aspect_visibleKey,
        .read_ui = popup_read_ui,
        .frame_count = popup_frame_count,
    };
    static const struct FM_Xp5AspectBrightFrameBinding bright_frame = {
        .borrowed_code = FM_STOCK_ASPECT_65_24,
        .seven_six_code = FM_STOCK_ASPECT_7_6,
        .hidden = hidden,
        .applied_ratio = FM_StockPictureAspect_applied,
        .contrast = FM_Xp5Aspect_contrast,
        .large_classic_picture = FM_Xp5Aspect_largeClassicPicture,
        .native = FM_Xp5Aspect_native,
        .crop = FM_Xp5Aspect_crop,
        .draw_line = draw_line,
    };
    FM_MenuStock_extend(&menu);
    FM_Xp5AspectLists_install(visible, replace_artwork);
    FM_Xp5AspectPopup_install(&popup);
    FM_Xp5AspectBrightFrame_bind(&bright_frame);
}
FM_ON(FM_BootSettings, install_stock_aspect);
