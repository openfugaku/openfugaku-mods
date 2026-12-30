/* Overlays over the shooting display: which are wanted, their stack, their
 * keys and touch, and the one that failed. */
#include "target/fm_focal_host_compile.h"
#include "include/target/fm_focal_host_provider.h"
#include "include/fm_focal_host_touch.h"

struct overlay {
    const struct FM_FocalOverlay *descriptor;
    unsigned char shown;
    /* It failed: not wanted again until `shown` once answers 0. */
    unsigned char dropped;
};
/* From the bottom of the stack up. A record's place may change as others
 * attach, all at start-up; a key's owner names one afterwards. */
static struct overlay overlays[FM_FOCAL_OVERLAYS];
static unsigned int overlay_count;
static volatile unsigned int shown_count;
/* Changes each time overlays appear over nothing. */
static unsigned int opening;
/* The overlay whose content left the toolkit with an error, plus one. */
static unsigned int faulted;
static int touch_open;

/* The frame has one set of artwork and one touch profile: the topmost shown
 * overlay's that names any. */
void FM_FocalHost__useOverlays(void)
{
    const struct Focal_Artwork *artwork = 0;
    const struct Focal_GestureParams *touch = 0;
    unsigned int index;
    for (index = 0; index < overlay_count; ++index) {
        if (!overlays[index].shown) continue;
        if (overlays[index].descriptor->artwork) artwork = overlays[index].descriptor->artwork;
        if (overlays[index].descriptor->touch) touch = overlays[index].descriptor->touch;
    }
    /* The render task may still be drawing the closed page's last frame. Overlays without artwork keep the
     * page's: the empty set has no functions to call for that frame's icons. */
    if (!artwork) artwork = FM_FocalHost__scene.artwork;
    FM_FocalHost__scene = (struct FM_FocalHostScene){
        0, artwork ? artwork : FM_FocalEngine_noArtwork(), touch ? touch : FM_FocalEngine_noTouch(), 1};
}

static void follow_touch(void)
{
    const int wants = FM_FocalHost__scene.touch != FM_FocalEngine_noTouch();
    if (wants == touch_open) return;
    touch_open = wants;
    if (wants) FM_FocalHost_touchOpen();
    else FM_FocalHost_touchClose();
}

/* ---- Attaching -------------------------------------------------------------- */

int FM_FocalHost_attachOverlay(const struct FM_FocalOverlay *overlay)
{
    unsigned int index, place;
    int result;
    if (FM_FocalHost_tearingDown()) return FM_FOCAL_ERROR_STOPPING;
    if (!overlay || !overlay->shown || !overlay->component) return FM_FOCAL_ERROR_INVALID_CONFIG;
    if (!FM_FocalHost_supports(FM_FOCAL_CAPABILITY_OVERLAYS)) return FM_FOCAL_ERROR_UNSUPPORTED;
    for (index = 0; index < overlay_count; ++index)
        if (overlays[index].descriptor == overlay) return FM_FOCAL_ERROR_ATTACHED;
    if (FM_FocalHost__exclusive()) return FM_FOCAL_ERROR_EXCLUSIVE;
    if (overlay_count == FM_FOCAL_OVERLAYS) return FM_FOCAL_ERROR_FULL;
    if ((result = FM_FocalHost__start())) return result;
    for (place = overlay_count; place && overlays[place - 1u].descriptor->order > overlay->order; --place)
        overlays[place] = overlays[place - 1u];
    overlays[place] = (struct overlay){overlay, 0, 0};
    ++overlay_count;
    FM_FocalHost_changed();
    return 0;
}

int FM_FocalHost_overlayShown(const struct FM_FocalOverlay *overlay)
{
    unsigned int index;
    for (index = 0; index < overlay_count; ++index)
        if (overlays[index].descriptor == overlay) return overlays[index].shown;
    return 0;
}

/* ---- Following --------------------------------------------------------------- */

static int wanted(struct overlay *overlay, int recorded)
{
    if (!overlay->descriptor->shown()) {
        overlay->dropped = 0;
        return 0;
    }
    return !overlay->dropped && (!recorded || overlay->descriptor->recordable);
}

int FM_FocalHost__overlaysWanted(void)
{
    unsigned int index;
    for (index = 0; index < overlay_count; ++index)
        if (!overlays[index].dropped && overlays[index].descriptor->shown()) return 1;
    return 0;
}

unsigned int FM_FocalHost__overlaysShown(void) { return shown_count; }
unsigned int FM_FocalHost__overlaysOpening(void) { return opening; }

int FM_FocalHost__overlaysFollow(int page_open)
{
    unsigned int index, count = 0;
    int allowed, recorded, changed = 0;
    if (!overlay_count) return 0;
    allowed = !page_open && !FM_FocalHost_failed() && FM_FocalHostProvider_shooting();
    recorded = allowed && FM_FocalHostProvider_outputRecorded();
    for (index = 0; index < overlay_count; ++index) {
        const unsigned char want = (unsigned char)(wanted(&overlays[index], recorded) && allowed);
        if (want != overlays[index].shown) changed = 1;
        overlays[index].shown = want;
        count += want;
    }
    if (!changed) return count != 0;
    if (count && !shown_count) ++opening;
    shown_count = count;
    /* A page that opened keeps its own touch capture: only the overlays'
     * leaving to stock closes theirs. */
    if (page_open) touch_open = 0;
    else {
        FM_FocalHost__useOverlays();
        follow_touch();
    }
    return count != 0;
}

void FM_FocalHost__overlaysHidden(void)
{
    unsigned int index;
    for (index = 0; index < overlay_count; ++index) overlays[index].shown = 0;
    shown_count = 0;
    if (touch_open) FM_FocalHost_touchClose();
    touch_open = 0;
}

/* The `index`th shown overlay from the bottom. */
static struct overlay *shown_at(unsigned int index)
{
    unsigned int at;
    for (at = 0; at < overlay_count; ++at)
        if (overlays[at].shown && !index--) return &overlays[at];
    return 0;
}

void FM_FocalHost__overlayDeclare(unsigned int index)
{
    const struct overlay *overlay = shown_at(index);
    if (overlay) overlay->descriptor->component();
}

void FM_FocalHost__overlayFaulted(unsigned int index)
{
    const struct overlay *overlay = shown_at(index);
    if (overlay && !faulted) faulted = (unsigned int)(overlay - overlays) + 1u;
}

int FM_FocalHost__overlayDrop(void)
{
    unsigned int index = overlay_count;
    if (!shown_count) return 0;
    if (faulted) index = faulted - 1u;
    else while (index && !overlays[--index].shown) {}
    faulted = 0;
    overlays[index].dropped = 1;
    return 1;
}

/* ---- Keys --------------------------------------------------------------------- */

int FM_FocalHost__overlayKey(unsigned int key, unsigned int phase)
{
    unsigned int index;
    if (!shown_count) return 0;
    for (index = overlay_count; index--;) {
        const struct overlay *overlay = &overlays[index];
        if (!overlay->shown || !overlay->descriptor->key ||
            !overlay->descriptor->key(key, phase, 0)) continue;
        if (FM_FocalHost__pressed(phase)) FM_FocalHost__ownKey(key, FM_FOCAL_OWNER_OVERLAY + index);
        return 1;
    }
    return 0;
}

void FM_FocalHost__overlayTaken(unsigned int index, unsigned int key, unsigned int phase)
{
    if (index < overlay_count && overlays[index].descriptor->key)
        (void)overlays[index].descriptor->key(key, phase, 1);
}
