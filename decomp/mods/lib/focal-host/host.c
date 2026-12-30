/* What attached to the Focal host: the pages and which one is open, and the
 * frames, keys and notices each gets. Overlays are in overlays.c. */
#include "target/fm_focal_host_compile.h"
#include "include/target/fm_focal_host_provider.h"
#include "include/fm_focal_host_touch.h"
#include "fm_elapsed.h"

FM_FOCAL_SHARED struct FM_FocalHostScene FM_FocalHost__scene;
const struct FM_FocalWarm *FM_FocalHost__warm;
const struct FM_FocalHostFaults *FM_FocalHost__faults;

static const struct FM_FocalPage *pages[FM_FOCAL_PAGES];
static unsigned int page_count;
/* A warm or resident page, which has the host to itself. */
static const struct FM_FocalPage *exclusive;
/* The page that is open: from the key or the step that opened it. */
static const struct FM_FocalPage *open_page;
/* The page asked for, until its next step. */
static const struct FM_FocalPage *volatile requested_page;
/* A page was open at the last step: its component is declared. */
static volatile unsigned int page_open;
static int started;

/* What the host decided at the last step; tools read it by name. */
volatile struct {
    unsigned int steps, wanted, opens, closes, page_open, page_steps;
} FM_FocalHostArbitration;

/* ---- What the host draws and reads input with ----------------------------- */

/* The latest output boundary, on the host's milliseconds; 0 before the first. */
static unsigned int boundary_ms;
/* A boundary older than this says nothing about the next one. */
#define HOST_BOUNDARY_FRESH_MS 25u

void FM_FocalHost__clockBoundary(void)
{
    const struct FM_FocalPage *page = FM_FocalHost__scene.page;
    if (page && page->clock) {
        if (page->clock->boundary) page->clock->boundary();
    } else boundary_ms = FM_FocalHost_timestampMs();
}

unsigned int FM_FocalHost__clockCounts(unsigned int periods_ahead, float counts_per_ms)
{
    const struct FM_FocalPage *page = FM_FocalHost__scene.page;
    if (page && page->clock) return page->clock->counts(periods_ahead);
    /* The next presentation in the touch panel's counts, on a 60 Hz output. */
    const unsigned int count = (unsigned int)counts_per_ms;
    const unsigned int period = (unsigned int)(counts_per_ms * 50.0f / 3.0f);
    const unsigned int now_ms = FM_FocalHost_timestampMs();
    const unsigned int since_ms = FM_Elapsed_since(now_ms, boundary_ms);
    if (boundary_ms && since_ms < HOST_BOUNDARY_FRESH_MS) {
        const unsigned int elapsed = since_ms * count;
        return boundary_ms * count + (elapsed < period ? period : elapsed + period) +
            periods_ahead * period;
    }
    return now_ms * count + (periods_ahead + 1u) * period;
}

void FM_FocalHost__usePage(const struct FM_FocalPage *page)
{
    FM_FocalHost__scene = (struct FM_FocalHostScene){page, page->artwork, page->touch, 1};
}

/* The phases filters receive have one value set on every body (fm_input.h). */
enum { PHASE_RELEASE = 0x80 };

int FM_FocalHost__pressed(unsigned int phase)
{
    const struct FM_FocalPage *page = FM_FocalHost__scene.page;
    return page ? page->key_pressed(phase) : phase != PHASE_RELEASE;
}

int FM_FocalHost__released(unsigned int phase)
{
    const struct FM_FocalPage *page = FM_FocalHost__scene.page;
    return page ? page->key_released(phase) : phase == PHASE_RELEASE;
}

/* ---- Attaching ------------------------------------------------------------ */

int FM_FocalHost_supports(enum FM_FocalCapability capability)
{
    if (capability == FM_FOCAL_CAPABILITY_TOUCH) return FM_FocalHostProvider_touchPresent();
    return (FM_FocalHostProvider_capabilities() >> (unsigned int)capability & 1u) != 0;
}

/* Once, with the first thing attached. A start that fails is not repeated:
 * what it registered stays registered. */
static int start(void)
{
    int result;
    if (started) return started < 0 ? started : 0;
    if ((result = FM_FocalHost__stacksCreate())) return result;
    result = FM_FocalHostProvider_touchWake(FM_FocalEngine_touchWake) ? FM_FOCAL_ERROR_INVALID_CONFIG : 0;
    if (!result) result = FM_FocalHostProvider_filter(FM_FocalHost__filter);
    if (!result) result = FM_FocalHostProvider_filterResult(FM_FocalHost__filterResult);
    if (!result) result = FM_FocalHostProvider_observe();
    if (!result && FM_FocalHostProvider_hold(FM_FocalHost__stop, 0) < 0)
        result = FM_FOCAL_ERROR_TEARDOWN_HOLD;
    started = result ? result : 1;
    /* What did register finds no page and does nothing. */
    if (result) FM_FocalHost__scene.attached = 0;
    return result;
}

int FM_FocalHost__start(void)
{
    if (!FM_FocalHost__scene.attached) FM_FocalHost__useOverlays();
    return start();
}

int FM_FocalHost__exclusive(void) { return exclusive != 0; }

static int complete(const struct FM_FocalPage *page)
{
    if (!page || !page->root || !page->root->key || !page->root->step || !page->root->component ||
        !page->artwork || !page->key_pressed || !page->key_released ||
        (!page->touch && FM_FocalHostProvider_touchPresent()))
        return 0;
    return !(page->warm || page->resident) || !page->standby;
}

int FM_FocalHost_attachPage(const struct FM_FocalPage *page)
{
    const int alone = page && (page->warm || page->resident);
    unsigned int index;
    int result;
    if (FM_FocalHost_tearingDown()) return FM_FOCAL_ERROR_STOPPING;
    if (!complete(page)) return FM_FOCAL_ERROR_INVALID_CONFIG;
    for (index = 0; index < page_count; ++index)
        if (pages[index] == page) return FM_FOCAL_ERROR_ATTACHED;
    if (exclusive || (alone && (page_count || started))) return FM_FOCAL_ERROR_EXCLUSIVE;
    if (page_count == FM_FOCAL_PAGES) return FM_FOCAL_ERROR_FULL;
    if ((result = FM_FocalHostProvider_admit(page)) || (result = FM_FocalFrames_admit(page)))
        return result;
    if (!page_count) FM_FocalHost__usePage(page);
    if (alone) {
        exclusive = page;
        FM_FocalHost__warm = page->warm;
    }
    if ((result = start())) {
        exclusive = 0;
        FM_FocalHost__warm = 0;
        return result;
    }
    pages[page_count++] = page;
    FM_FocalHost_changed();
    return 0;
}

/* ---- Opening --------------------------------------------------------------- */

static int attached(const struct FM_FocalPage *page)
{
    unsigned int index;
    for (index = 0; index < page_count; ++index)
        if (pages[index] == page) return 1;
    return 0;
}

int FM_FocalHost_requestOpen(const struct FM_FocalPage *page)
{
    if (!page || !attached(page)) return FM_FOCAL_ERROR_ATTACHED;
    if (FM_FocalHost_tearingDown()) return FM_FOCAL_ERROR_STOPPING;
    if (FM_FocalHost_failed()) return FM_FOCAL_ERROR_FAILED;
    if ((open_page && open_page != page) || (requested_page && requested_page != page))
        return FM_FOCAL_ERROR_PAGE_OPEN;
    requested_page = page;
    FM_FocalHost_schedule();
    return 0;
}

int FM_FocalHost_pageOpen(void) { return page_open != 0; }
int FM_FocalHost_pageIsOpen(const struct FM_FocalPage *page) { return page_open && open_page == page; }

int FM_FocalHost__onDemand(void) { return !exclusive; }

/* With nothing open or wanted the toolkit and the display may close, and the
 * next key creates them again: reporting mere attachment here kept a closed
 * toolkit from ever coming back, so MENU opened stock's menu with no Focal
 * page over it. */
int FM_FocalHost__standby(void)
{
    unsigned int index;
    if (page_open || requested_page || FM_FocalHost__overlaysShown() || FM_FocalHost__overlaysWanted())
        return 1;
    for (index = 0; index < page_count; ++index)
        if (pages[index]->standby && pages[index]->standby()) return 1;
    return 0;
}

/* ---- The step -------------------------------------------------------------- */

static enum FM_FocalStep step_pages(void)
{
    const struct FM_FocalPage *const was = open_page;
    const struct FM_FocalPage *const asked = requested_page;
    const struct FM_FocalPage *next = 0;
    enum FM_FocalStep next_step = FM_FOCAL_IDLE;
    unsigned int index;
    /* Every provider steps, since each follows its own state. The open page
     * stays open while it answers anything but IDLE; a page that holds its
     * frame is open too, and the hold goes to the host: read as closed, its
     * component vanished and its storage was retired. Then the page that was
     * asked for, then the first in the order they attached. */
    for (index = 0; index < page_count; ++index) {
        const struct FM_FocalPage *page = pages[index];
        const enum FM_FocalStep result = page->root->step();
        if (result == FM_FOCAL_IDLE) continue;
        if (!next || page == was || (page == asked && next != was)) {
            next = page;
            next_step = result;
        }
    }
    if (asked) requested_page = 0;
    open_page = next;
    if (next && next != FM_FocalHost__scene.page) FM_FocalHost__usePage(next);
    return next_step;
}

enum FM_FocalStep FM_FocalHost__step(void)
{
    enum FM_FocalStep result;
    int overlays;
    ++FM_FocalHostArbitration.steps;
    if (exclusive) {
        requested_page = 0;
        result = exclusive->root->step();
        open_page = result == FM_FOCAL_IDLE ? 0 : exclusive;
        page_open = open_page != 0;
        return result;
    }
    result = step_pages();
    page_open = open_page != 0;
    overlays = FM_FocalHost__overlaysFollow(open_page != 0);
    if (!open_page) FM_FocalHost__useOverlays();
    FM_FocalHostArbitration.page_open = page_open;
    FM_FocalHostArbitration.page_steps += page_open;
    if (page_open) return result;
    return overlays ? FM_FOCAL_LAYOUT : FM_FOCAL_IDLE;
}

void FM_FocalHost__component(FM_FocalComponent *component, const void **props,
                             unsigned int *opening)
{
    const struct FM_FocalPage *page = exclusive ? exclusive : page_open ? open_page : 0;
    if (page) {
        page->root->component(component, props, opening);
        return;
    }
    *component = FM_FocalHost__overlaysShown() ? FM_FocalHost__overlayRoot : 0;
    if (props) *props = 0;
    if (opening) *opening = FM_FocalHost__overlaysOpening();
}

/* After the step's layout: observers, then the display of a page or overlay
 * that leaves showing to the host. */
void FM_FocalHost__updated(void)
{
    FM_FocalComponent component;
    unsigned int index;
    int result;
    if (exclusive) {
        FM_FOCAL_OBSERVE(updated);
        return;
    }
    for (index = 0; index < page_count; ++index)
        if (pages[index]->observer && pages[index]->observer->updated)
            pages[index]->observer->updated();
    if (page_open && open_page && open_page->shows_itself) return;
    FM_FocalHost__component(&component, 0, 0);
    if (!component || FM_FocalHost_displayState() != FM_FOCAL_DISPLAY_RUNNING) return;
    if (page_open && open_page && open_page->covered && open_page->covered()) {
        if (!FM_FocalHost_displayHidden()) FM_FocalHost_release();
    } else if (FM_FocalHost_displayHidden()) {
        result = FM_FocalHost_show();
        if (result < 0) FM_FocalHost_fail(result);
        else if (result) FM_FocalHost_schedule();
    }
}

/* ---- Keys ------------------------------------------------------------------ */

/* Record who took a press. Phases are read as the page that took it reads
 * them, and a one-shot code has no later phase to own. */
static void own(const struct FM_FocalPage *page, unsigned int owner, unsigned int key,
                unsigned int phase)
{
    if (page->key_pressed(phase) && (!page->key_has_release || page->key_has_release(key)))
        FM_FocalHost__ownKey(key, owner);
}

/* A code without a release. With no page open any provider may know it. */
int FM_FocalHost__oneShot(unsigned int key)
{
    const struct FM_FocalPage *page = exclusive ? exclusive : open_page;
    unsigned int index;
    if (page) return page->key_has_release && !page->key_has_release(key);
    for (index = 0; index < page_count; ++index)
        if (pages[index]->key_has_release && !pages[index]->key_has_release(key)) return 1;
    return 0;
}

/* After a failure the host takes no keys, except one that a provider reads as
 * a new entry. */
static int retry(unsigned int key, unsigned int phase)
{
    unsigned int index;
    for (index = 0; index < page_count; ++index)
        if (pages[index]->retry && pages[index]->retry(key, phase)) return 1;
    return 0;
}

static unsigned int index_of(const struct FM_FocalPage *page)
{
    unsigned int index;
    for (index = 0; index < page_count && pages[index] != page; ++index) {}
    return index;
}

int FM_FocalHost__key(unsigned int key, unsigned int phase, int taken)
{
    const unsigned int owner = taken ? FM_FocalHost__keyOwner(key) : FM_FOCAL_OWNER_NONE;
    unsigned int index;
    int result;
    if (exclusive) return exclusive->root->key(key, phase, taken);
    if (owner >= FM_FOCAL_OWNER_OVERLAY) {
        FM_FocalHost__overlayTaken(owner - FM_FOCAL_OWNER_OVERLAY, key, phase);
        return 1;
    }
    if (!taken && FM_FocalHost__overlayKey(key, phase)) return 1;
    if (FM_FocalHost_failed()) {
        if (!retry(key, phase)) return taken;
        FM_FocalHost_clearFailure();
    }
    if (owner) {
        (void)pages[owner - FM_FOCAL_OWNER_PAGE]->root->key(key, phase, 1);
        return 1;
    }
    if (open_page) {
        result = open_page->root->key(key, phase, taken);
        if (result && !taken) own(open_page, FM_FOCAL_OWNER_PAGE + index_of(open_page), key, phase);
        return result;
    }
    /* No page is open: the first to take the key opens its page. */
    for (index = 0; index < page_count; ++index) {
        const struct FM_FocalPage *page = pages[index];
        result = page->root->key(key, phase, taken);
        if (!result) continue;
        if (!taken) {
            open_page = page;
            FM_FocalHost__usePage(page);
            own(page, FM_FOCAL_OWNER_PAGE + index, key, phase);
            FM_FocalHost_schedule();
        }
        return result;
    }
    return taken;
}

void FM_FocalHost__keyResult(unsigned int key, unsigned int phase, int consumed)
{
    unsigned int index;
    for (index = 0; index < page_count; ++index)
        if (pages[index]->root->key_result)
            pages[index]->root->key_result(key, phase, consumed);
    /* A key may have opened a stock menu, left shooting or closed a page:
     * look at the next step. */
    if (!exclusive && (page_open || FM_FocalHost__overlaysShown())) FM_FocalHost_schedule();
}

/* ---- Notices --------------------------------------------------------------- */

int FM_FocalHost__stopPages(void)
{
    unsigned int index;
    int stopped = 1;
    for (index = 0; index < page_count; ++index)
        if (pages[index]->root->stop && !pages[index]->root->stop()) stopped = 0;
    if (!stopped) return 0;
    if (FM_FocalHost__overlaysShown()) FM_FocalHost__overlaysHidden();
    if (!exclusive) {
        page_open = 0;
        open_page = 0;
    }
    return 1;
}

/* The page that was open, or the one it was opening for; every provider when
 * nothing was open yet, since any may have been about to. */
void FM_FocalHost__pagesFailed(int error)
{
    const struct FM_FocalPage *page = exclusive ? exclusive : open_page ? open_page : requested_page;
    unsigned int index;
    requested_page = 0;
    if (FM_FocalHost__overlaysShown()) FM_FocalHost__overlaysHidden();
    page_open = 0;
    open_page = 0;
    for (index = 0; index < page_count; ++index)
        if ((!page || pages[index] == page) && pages[index]->root->failed)
            pages[index]->root->failed(error);
}

void FM_FocalHost__contextLostNotice(void)
{
    unsigned int index;
    for (index = 0; index < page_count; ++index)
        if (pages[index]->root->context_lost) pages[index]->root->context_lost();
}

/* ---- What a generation's provider reports ---------------------------------- */

void FM_FocalHost_settingsApplied(void) { FM_FocalEngine_settingsApplied(); }
void FM_FocalHost_stockFrame(void) { FM_FocalEngine_stockFrame(); }
void FM_FocalHost_outputBoundary(void) { FM_FocalEngine_outputBoundary(); }
int FM_FocalHost_setScreenSize(unsigned int width, unsigned int height)
{
    return FM_FocalEngine_setScreenSize(width, height);
}
