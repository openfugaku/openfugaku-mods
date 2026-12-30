#include "fm_raw_develop.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct fake_host {
    enum FM_RawDevelopScreen screen;
    struct FM_RawDevelopParams hw_params;
    struct FM_RawDevelopParams as_shot;
    enum FM_RawDevelopKey last_press;
    enum FM_RawDevelopKey last_release;
    int press_count;
    int release_count;
    int apply_count;
    int revert_count;
    int change_count;
    int slow_back, slow_store;  /* the test changes the screen itself */
    int draft, draft_calls;
};

static void fake_draft(void *ctx, int draft)
{
    struct fake_host *h = (struct fake_host *)ctx;
    h->draft = draft;
    ++h->draft_calls;
}

static void fake_press(void *ctx, enum FM_RawDevelopKey key)
{
    struct fake_host *h = (struct fake_host *)ctx;
    h->last_press = key;
    ++h->press_count;
    if (key == FM_RAWDEV_KEY_Q && h->screen == FM_RAWDEV_SCREEN_RAW_LIST)
        h->screen = FM_RAWDEV_SCREEN_PROCESSING;
    else if (key == FM_RAWDEV_KEY_BACK && h->slow_back)
        ;
    else if (key == FM_RAWDEV_KEY_BACK && h->screen == FM_RAWDEV_SCREEN_PREVIEW)
        h->screen = FM_RAWDEV_SCREEN_RAW_LIST;
    else if (key == FM_RAWDEV_KEY_BACK && h->screen == FM_RAWDEV_SCREEN_RAW_LIST)
        h->screen = FM_RAWDEV_SCREEN_MENU;      /* the list was opened from PLAYBACK MENU */
    else if (key == FM_RAWDEV_KEY_BACK && h->screen == FM_RAWDEV_SCREEN_MENU)
        h->screen = FM_RAWDEV_SCREEN_FRAME;
    else if (key == FM_RAWDEV_KEY_OK && h->screen == FM_RAWDEV_SCREEN_PREVIEW && !h->slow_store)
        h->screen = FM_RAWDEV_SCREEN_FRAME;     /* stock leaves RAW CONVERSION after a store */
}

static void fake_release(void *ctx, enum FM_RawDevelopKey key)
{
    struct fake_host *h = (struct fake_host *)ctx;
    h->last_release = key;
    ++h->release_count;
}

static void fake_read(void *ctx, struct FM_RawDevelopParams *out)
{
    struct fake_host *h = (struct fake_host *)ctx;
    *out = h->hw_params;
}

static void fake_apply(void *ctx, const struct FM_RawDevelopParams *desired,
                       const struct FM_RawDevelopParams *applied)
{
    struct fake_host *h = (struct fake_host *)ctx;
    (void)applied;
    h->hw_params = *desired;
    ++h->apply_count;
}

static void fake_revert(void *ctx)
{
    struct fake_host *h = (struct fake_host *)ctx;
    h->hw_params = h->as_shot;
    ++h->revert_count;
}

static void fake_changed(void *ctx, enum FM_RawDevelopPhase phase)
{
    struct fake_host *h = (struct fake_host *)ctx;
    (void)phase;
    ++h->change_count;
}

static void init_pair(struct FM_RawDevelop *rd, struct fake_host *h)
{
    memset(h, 0, sizeof(*h));
    h->screen = FM_RAWDEV_SCREEN_FRAME;
    h->as_shot.push_pull = 3;
    h->as_shot.film = 1;
    h->as_shot.clarity = 5;
    h->hw_params = h->as_shot;
    struct FM_RawDevelopOps ops = {
        .context = h,
        .press_key = fake_press,
        .release_key = fake_release,
        .read_params = fake_read,
        .apply_params = fake_apply,
        .revert_as_shot = fake_revert,
        .on_changed = fake_changed,
    };
    FM_RawDevelop_init(rd, &ops);
}

static void test_edit_coalesce_and_create(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    init_pair(&rd, &h);

    uint32_t t = 100;
    FM_RawDevelop_open(&rd, t, 1);
    assert(rd.phase == FM_RAWDEV_OPENING);
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.phase == FM_RAWDEV_OPENING);

    h.screen = FM_RAWDEV_SCREEN_RAW_LIST;
    t += 50;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.phase == FM_RAWDEV_READY);
    assert(rd.as_shot.film == 1);

    /* Edit film -> auto preview submits Q. */
    struct FM_RawDevelopParams p = rd.desired;
    p.film = 4;
    FM_RawDevelop_setParams(&rd, &p);
    assert(FM_RawDevelop_isDirty(&rd));

    t += 20;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.phase == FM_RAWDEV_PREVIEW_SUBMIT);
    t += 20;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.phase == FM_RAWDEV_DEVELOPING);
    assert(h.hw_params.film == 4);
    assert(h.last_press == FM_RAWDEV_KEY_Q);

    /* Release Q after 60ms, and make two rapid edits while still developing. */
    t += 70;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(h.release_count == 1);
    p.highlight = 5;
    FM_RawDevelop_setParams(&rd, &p);
    p.clarity = 8;
    FM_RawDevelop_setParams(&rd, &p);

    /* First develop finishes -> coalesced edits trigger BACK -> re-submit. */
    h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    t += 100;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.phase == FM_RAWDEV_PREVIEW_BACK);
    assert(rd.preview_count == 1);

    /* Step sends BACK -> returns to RAW_LIST -> re-submits with highlight=5, clarity=8. */
    t += 50;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(h.screen == FM_RAWDEV_SCREEN_RAW_LIST);
    t += 70; /* release BACK */
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.phase == FM_RAWDEV_PREVIEW_SUBMIT);
    t += 50; /* gap elapsed -> apply + send Q */
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.phase == FM_RAWDEV_DEVELOPING);
    assert(h.hw_params.highlight == 5 && h.hw_params.clarity == 8);

    /* Second develop finishes -> PREVIEW_READY. */
    t += 70;
    FM_RawDevelop_step(&rd, h.screen, t);
    h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    t += 100;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(FM_RawDevelop_previewMatches(&rd));
    assert(rd.preview_count == 2);

    /* CREATE when already clean on preview -> posts OK directly. */
    FM_RawDevelop_requestCreate(&rd);
    t += 50;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.phase == FM_RAWDEV_CREATING);
    t += 50;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(h.last_press == FM_RAWDEV_KEY_OK);
    t += 70;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.phase == FM_RAWDEV_CREATED);
    assert(rd.created_any == 1 && rd.create_count == 1);
}

/* A target that develops previews as drafts: a save develops the JPEG again
 * at full size before it posts OK, and an edit after that is a draft again. */
static void test_draft_preview_redevelops_for_create(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    init_pair(&rd, &h);
    rd.ops.set_draft = fake_draft;

    uint32_t t = 100;
    FM_RawDevelop_open(&rd, t, 1);
    h.screen = FM_RAWDEV_SCREEN_RAW_LIST;
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    assert(rd.phase == FM_RAWDEV_READY);

    struct FM_RawDevelopParams p = rd.desired;
    p.film = 4;
    FM_RawDevelop_setParams(&rd, &p);
    FM_RawDevelop_step(&rd, h.screen, t += 20);
    FM_RawDevelop_step(&rd, h.screen, t += 20);
    assert(rd.phase == FM_RAWDEV_DEVELOPING && h.last_press == FM_RAWDEV_KEY_Q);
    assert(h.draft_calls == 1 && h.draft == 1 && rd.preview_draft);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(rd.phase == FM_RAWDEV_PREVIEW_READY && FM_RawDevelop_previewMatches(&rd));

    /* Save: the draft on screen is not stored; BACK, then a full Q, then OK. */
    FM_RawDevelop_requestCreate(&rd);
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    assert(rd.phase == FM_RAWDEV_PREVIEW_BACK);
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    assert(h.last_press == FM_RAWDEV_KEY_BACK && h.screen == FM_RAWDEV_SCREEN_RAW_LIST);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(rd.phase == FM_RAWDEV_PREVIEW_SUBMIT);
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    assert(rd.phase == FM_RAWDEV_DEVELOPING && h.last_press == FM_RAWDEV_KEY_Q);
    assert(h.draft_calls == 2 && h.draft == 0 && !rd.preview_draft);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(rd.phase == FM_RAWDEV_CREATING);
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    assert(h.last_press == FM_RAWDEV_KEY_OK);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(rd.phase == FM_RAWDEV_CREATED && rd.create_count == 1 && rd.preview_count == 2);
}

/* Zoomed and idle: the shown values develop once more with full-size passes (draft mode 2); an edit
 * after it previews as a draft again, and a save still develops at full size. */
static void test_full_preview_for_zoom(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    init_pair(&rd, &h);
    rd.ops.set_draft = fake_draft;

    uint32_t t = 100;
    FM_RawDevelop_open(&rd, t, 1);
    h.screen = FM_RAWDEV_SCREEN_RAW_LIST;
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    assert(!FM_RawDevelop_requestFull(&rd));            /* nothing previewed yet */
    struct FM_RawDevelopParams p = rd.desired;
    p.film = 4;
    FM_RawDevelop_setParams(&rd, &p);
    FM_RawDevelop_step(&rd, h.screen, t += 20);
    FM_RawDevelop_step(&rd, h.screen, t += 20);
    assert(h.draft == 1);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(rd.phase == FM_RAWDEV_PREVIEW_READY);

    assert(FM_RawDevelop_requestFull(&rd));
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    assert(rd.phase == FM_RAWDEV_PREVIEW_BACK);
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    assert(rd.phase == FM_RAWDEV_DEVELOPING && h.draft_calls == 2 && h.draft == 2);
    assert(rd.preview_draft && rd.preview_full);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(rd.phase == FM_RAWDEV_PREVIEW_READY && rd.preview_count == 2 && !rd.want_full);
    assert(!FM_RawDevelop_requestFull(&rd));            /* once per development */

    p.film = 5;
    FM_RawDevelop_setParams(&rd, &p);
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    FM_RawDevelop_step(&rd, h.screen, t += 50);
    assert(rd.phase == FM_RAWDEV_DEVELOPING && h.draft == 1 && !rd.preview_full);
}

static void test_revert_and_close(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    init_pair(&rd, &h);

    uint32_t t = 100;
    FM_RawDevelop_open(&rd, t, 0);
    h.screen = FM_RAWDEV_SCREEN_RAW_LIST;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.phase == FM_RAWDEV_READY);

    struct FM_RawDevelopParams p = rd.desired;
    p.film = 7;
    FM_RawDevelop_setParams(&rd, &p);
    FM_RawDevelop_revertAsShot(&rd);
    t += 50;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(h.revert_count == 1);
    assert(rd.desired.film == 1 && !FM_RawDevelop_isDirty(&rd));

    /* Close from RAW_LIST unwinds through PLAYBACK MENU to FRAME -> IDLE. */
    FM_RawDevelop_close(&rd, t);
    assert(rd.phase == FM_RAWDEV_CLOSING);
    t += 50;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(h.screen == FM_RAWDEV_SCREEN_MENU);
    for (int i = 0; i < 6 && rd.phase != FM_RAWDEV_IDLE; ++i) FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(h.screen == FM_RAWDEV_SCREEN_FRAME);
    assert(rd.phase == FM_RAWDEV_IDLE);
}

static void test_timeout_fails_cleanly(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    init_pair(&rd, &h);

    FM_RawDevelop_open(&rd, 100, 1);
    FM_RawDevelop_step(&rd, FM_RAWDEV_SCREEN_FRAME, 10200);
    assert(rd.phase == FM_RAWDEV_FAILED);
    assert(rd.fail_reason == 1);
}

/* To a finished preview of film `film`, on stock's preview screen. */
static uint32_t to_preview(struct FM_RawDevelop *rd, struct fake_host *h, uint16_t film)
{
    uint32_t t = 100;
    init_pair(rd, h);
    FM_RawDevelop_open(rd, t, 1);
    h->screen = FM_RAWDEV_SCREEN_RAW_LIST;
    FM_RawDevelop_step(rd, h->screen, t);
    struct FM_RawDevelopParams p = rd->desired;
    p.film = film;
    FM_RawDevelop_setParams(rd, &p);
    for (int i = 0; i < 4; ++i) FM_RawDevelop_step(rd, h->screen, t += 70);
    assert(h->screen == FM_RAWDEV_SCREEN_PROCESSING);
    h->screen = FM_RAWDEV_SCREEN_PREVIEW;
    FM_RawDevelop_step(rd, h->screen, t += 70);
    assert(FM_RawDevelop_previewMatches(rd));
    return t;
}

static void test_second_jpeg(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t = to_preview(&rd, &h, 4);
    FM_RawDevelop_requestCreate(&rd);
    for (int i = 0; i < 4; ++i) FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(rd.phase == FM_RAWDEV_CREATED && rd.create_count == 1);
    assert(!FM_RawDevelop_needsReopen(&rd));

    /* An edit after the store asks the host to open RAW CONVERSION again. */
    struct FM_RawDevelopParams p = rd.desired;
    p.film = 9;
    FM_RawDevelop_setParams(&rd, &p);
    FM_RawDevelop_requestCreate(&rd);
    assert(FM_RawDevelop_needsReopen(&rd));
    FM_RawDevelop_resume(&rd, t);
    h.hw_params = h.as_shot;    /* stock reopened with the as-shot values */
    h.screen = FM_RAWDEV_SCREEN_RAW_LIST;
    FM_RawDevelop_step(&rd, h.screen, t += 2000);
    assert(rd.phase == FM_RAWDEV_READY);
    assert(rd.as_shot.film == 1 && rd.desired.film == 9 && FM_RawDevelop_isDirty(&rd));
    for (int i = 0; i < 4; ++i) FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(h.hw_params.film == 9);
    h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    for (int i = 0; i < 4; ++i) FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(rd.phase == FM_RAWDEV_CREATED && rd.create_count == 2);
}

static void test_refused_store(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t = to_preview(&rd, &h, 4);
    h.slow_store = 1;
    FM_RawDevelop_requestCreate(&rd);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(h.last_press == FM_RAWDEV_KEY_OK);
    h.screen = FM_RAWDEV_SCREEN_OTHER;          /* CARD FULL */
    FM_RawDevelop_step(&rd, h.screen, t += 500);
    h.screen = FM_RAWDEV_SCREEN_RAW_LIST;
    FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(rd.phase == FM_RAWDEV_CREATING);     /* could still be on its way to the frame */
    FM_RawDevelop_step(&rd, h.screen, t += 1600);
    assert(rd.phase == FM_RAWDEV_READY);
    assert(rd.create_refused && !rd.created_any && !rd.create_count);
}

static void test_create_with_same_tick_release(void)
{
    /* The UI task slept through the develop: Q is released in the very step
     * that enters CREATING. OK must still go out, and once only. */
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t = 100;
    init_pair(&rd, &h);
    h.slow_store = 1;
    FM_RawDevelop_open(&rd, t, 1);
    h.screen = FM_RAWDEV_SCREEN_RAW_LIST;
    FM_RawDevelop_step(&rd, h.screen, t);
    FM_RawDevelop_requestCreate(&rd);
    FM_RawDevelop_step(&rd, h.screen, t += 20);
    FM_RawDevelop_step(&rd, h.screen, t += 20);
    assert(h.last_press == FM_RAWDEV_KEY_Q && rd.held_key == FM_RAWDEV_KEY_Q);
    h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    FM_RawDevelop_step(&rd, h.screen, t += 3000);
    assert(rd.phase == FM_RAWDEV_CREATING && rd.release_at_ms == rd.phase_at_ms);
    const int before = h.press_count;
    for (int i = 0; i < 40; ++i) FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(h.last_press == FM_RAWDEV_KEY_OK && h.press_count == before + 1);
}

static void test_one_back_per_screen(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t = to_preview(&rd, &h, 4);
    h.slow_back = 1;
    struct FM_RawDevelopParams p = rd.desired;
    p.film = 2;
    FM_RawDevelop_setParams(&rd, &p);
    const int before = h.press_count;
    for (int i = 0; i < 11; ++i) FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(h.press_count == before + 1);        /* stock needs a second to leave */
    for (int i = 0; i < 4; ++i) FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(h.press_count == before + 2);        /* a lost key is sent again */

    /* Closing sends one on each screen. */
    t = to_preview(&rd, &h, 4);
    h.slow_back = 1;
    FM_RawDevelop_close(&rd, t);
    const int closing = h.press_count;
    for (int i = 0; i < 8; ++i) FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(h.press_count == closing + 1);
    h.screen = FM_RAWDEV_SCREEN_RAW_LIST;
    for (int i = 0; i < 8; ++i) FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(h.press_count == closing + 2);
}

static void test_close_waits_for_stock(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t = to_preview(&rd, &h, 4);
    struct FM_RawDevelopParams p = rd.desired;
    p.film = 2;
    FM_RawDevelop_setParams(&rd, &p);
    while (h.screen != FM_RAWDEV_SCREEN_PROCESSING) FM_RawDevelop_step(&rd, h.screen, t += 70);
    FM_RawDevelop_close(&rd, t);
    for (int i = 0; i < 90; ++i) FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(rd.phase == FM_RAWDEV_CLOSING);      /* 9 s of develop */
    h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    for (int i = 0; i < 12; ++i) FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(rd.phase == FM_RAWDEV_IDLE && h.screen == FM_RAWDEV_SCREEN_FRAME);

    /* BACK during a store: the JPEG is counted, then the session closes. */
    t = to_preview(&rd, &h, 4);
    h.slow_store = 1;
    FM_RawDevelop_requestCreate(&rd);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    FM_RawDevelop_step(&rd, h.screen, t += 70);
    FM_RawDevelop_close(&rd, t);
    FM_RawDevelop_step(&rd, h.screen, t += 500);
    assert(rd.phase == FM_RAWDEV_CREATING && h.last_press == FM_RAWDEV_KEY_OK);
    h.screen = FM_RAWDEV_SCREEN_FRAME;
    FM_RawDevelop_step(&rd, h.screen, t += 500);
    FM_RawDevelop_step(&rd, h.screen, t += 100);
    assert(rd.phase == FM_RAWDEV_IDLE && rd.created_any);
}

static void test_tools_key_previews_without_create(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t = to_preview(&rd, &h, 4);
    assert(rd.preview_count == 1 && rd.create_count == 0);
    assert(FM_RawDevelop_previewMatches(&rd));

    /* A film-tools change with the same params dirties the development. */
    FM_RawDevelop_setToolsKey(&rd, 0x1234);
    assert(FM_RawDevelop_isDirty(&rd));
    assert(rd.want_preview);
    /* A repeated parameter push with equal values does not clear the tools
       dirtiness. */
    FM_RawDevelop_setParams(&rd, &rd.desired);
    assert(FM_RawDevelop_isDirty(&rd));

    for (int i = 0; i < 12 && rd.phase != FM_RAWDEV_DEVELOPING; ++i)
        FM_RawDevelop_step(&rd, FM_RAWDEV_SCREEN_RAW_LIST, t += 70);
    assert(rd.phase == FM_RAWDEV_DEVELOPING);
    h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    t += 70;
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.preview_count == 2);
    assert(rd.create_count == 0);
    assert(FM_RawDevelop_previewMatches(&rd));
    assert(!FM_RawDevelop_isDirty(&rd));
}

static void test_abort_releases_key(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t = to_preview(&rd, &h, 4);
    struct FM_RawDevelopParams p = rd.desired;
    p.film = 2;
    FM_RawDevelop_setParams(&rd, &p);
    while (rd.held_key == FM_RAWDEV_KEY_NONE) FM_RawDevelop_step(&rd, h.screen, t += 10);
    const int released = h.release_count;
    FM_RawDevelop_abort(&rd, t);
    assert(rd.phase == FM_RAWDEV_IDLE && h.release_count == released + 1);
    assert(h.press_count == h.release_count);
}

static struct { struct FM_RawDevelopParams params; uint64_t tools; int on; } held;

static int fake_held(void *ctx, const struct FM_RawDevelopParams *params, uint64_t tools_key)
{
    (void)ctx;
    return held.on && held.tools == tools_key && FM_RawDevelop_paramsEqual(&held.params, params);
}

/* A picture the caller holds is shown without a development; a JPEG of it still develops. */
static void test_held_picture_develops_nothing(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t = to_preview(&rd, &h, 4);
    rd.ops.picture_held = fake_held;
    struct FM_RawDevelopParams other = rd.desired;
    other.film = 2;
    held.params = other;
    held.tools = rd.tools_key;
    held.on = 1;
    const int presses = h.press_count;
    assert(FM_RawDevelop_isResting(&rd));
    FM_RawDevelop_setParams(&rd, &other);
    assert(FM_RawDevelop_pictureHeld(&rd));
    assert(FM_RawDevelop_isDirty(&rd) && FM_RawDevelop_isResting(&rd));
    for (int i = 0; i < 20; ++i) FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(h.press_count == presses && rd.phase == FM_RAWDEV_PREVIEW_READY && rd.preview_count == 1);

    /* Not held: BACK goes out; held again before Q: nothing develops. */
    held.on = 0;
    while (h.screen != FM_RAWDEV_SCREEN_RAW_LIST) {
        assert(!FM_RawDevelop_isResting(&rd));
        FM_RawDevelop_step(&rd, h.screen, t += 10);
    }
    held.on = 1;
    for (int i = 0; i < 20; ++i) FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(h.screen == FM_RAWDEV_SCREEN_RAW_LIST && rd.phase == FM_RAWDEV_READY && rd.preview_count == 1);

    assert(FM_RawDevelop_isResting(&rd));
    FM_RawDevelop_requestCreate(&rd);
    assert(!FM_RawDevelop_pictureHeld(&rd) && !FM_RawDevelop_isResting(&rd));
    for (int i = 0; i < 40 && !rd.create_count; ++i) {
        FM_RawDevelop_step(&rd, h.screen, t += 70);
        if (h.screen == FM_RAWDEV_SCREEN_PROCESSING) h.screen = FM_RAWDEV_SCREEN_PREVIEW;
    }
    assert(rd.create_count == 1 && rd.applied.film == 2);
    held.on = 0;
}

static struct { int starts, done, busy, leaving; } direct;
static enum FM_RawDevelopDirect fake_direct(void *ctx)
{
    (void)ctx;
    if (direct.busy) return FM_RAWDEV_DIRECT_BUSY;
    if (direct.leaving) return FM_RAWDEV_DIRECT_LEAVING;
    ++direct.starts;
    direct.done = 0;
    return FM_RAWDEV_DIRECT_STARTED;
}
static int fake_done(void *ctx) { (void)ctx; return direct.done; }

/* From the preview screen a change develops without one key and without a screen change. */
static void test_direct_development_presses_nothing(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t = to_preview(&rd, &h, 4);
    rd.ops.develop_direct = fake_direct;
    rd.ops.develop_done = fake_done;
    direct.starts = 0;
    for (int i = 0; i < 4; ++i) FM_RawDevelop_step(&rd, h.screen, t += 70);
    const int presses = h.press_count;
    struct FM_RawDevelopParams look = rd.desired;
    for (unsigned int film = 1; film <= 4; ++film) {        /* a quick dial turn: one at once, one after it */
        look.film = (uint16_t)film;
        FM_RawDevelop_setParams(&rd, &look);
        FM_RawDevelop_step(&rd, h.screen, t += 10);
        FM_RawDevelop_step(&rd, h.screen, t += 10);
    }
    assert(direct.starts == 1 && rd.applied.film == 1 && rd.phase == FM_RAWDEV_DEVELOPING && rd.preview_count == 1);
    direct.done = 1;
    for (int i = 0; i < 3; ++i) FM_RawDevelop_step(&rd, h.screen, t += 10);
    assert(direct.starts == 2 && rd.applied.film == 4 && rd.preview_count == 2);
    direct.done = 1;
    FM_RawDevelop_step(&rd, h.screen, t += 10);
    assert(rd.phase == FM_RAWDEV_PREVIEW_READY && FM_RawDevelop_previewMatches(&rd) && rd.preview_count == 3);
    assert(h.press_count == presses && h.screen == FM_RAWDEV_SCREEN_PREVIEW);

    /* Closing waits for the development, then goes back once. */
    look.film = 5;
    FM_RawDevelop_setParams(&rd, &look);
    FM_RawDevelop_step(&rd, h.screen, t += 10);
    FM_RawDevelop_step(&rd, h.screen, t += 10);
    assert(direct.starts == 3);
    FM_RawDevelop_close(&rd, t);
    for (int i = 0; i < 200; ++i) FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(h.press_count == presses && rd.phase == FM_RAWDEV_CLOSING);
    direct.done = 1;
    for (int i = 0; i < 3; ++i) FM_RawDevelop_step(&rd, h.screen, t += 10);
    assert(h.press_count == presses + 1);

    /* Stock still busy with the last picture: the change waits, and one that goes back to a held
     * picture develops nothing. Once stock has left its preview a development always follows, also for a close. */
    t = to_preview(&rd, &h, 4);
    rd.ops.develop_direct = fake_direct;
    rd.ops.develop_done = fake_done;
    rd.ops.picture_held = fake_held;
    for (int i = 0; i < 4; ++i) FM_RawDevelop_step(&rd, h.screen, t += 70);
    direct.starts = 0;
    direct.busy = 1;
    look = rd.desired;
    held.params = look;
    held.tools = rd.tools_key;
    held.on = 1;
    look.film = 7;
    FM_RawDevelop_setParams(&rd, &look);
    for (int i = 0; i < 9; ++i) FM_RawDevelop_step(&rd, h.screen, t += 10);
    assert(rd.phase == FM_RAWDEV_PREVIEW_BACK && !direct.starts);
    FM_RawDevelop_setParams(&rd, &held.params);
    for (int i = 0; i < 3; ++i) FM_RawDevelop_step(&rd, h.screen, t += 10);
    assert(rd.phase == FM_RAWDEV_PREVIEW_READY && !direct.starts);
    direct.busy = 0;
    direct.leaving = 1;
    FM_RawDevelop_setParams(&rd, &look);
    for (int i = 0; i < 3; ++i) FM_RawDevelop_step(&rd, h.screen, t += 10);
    const int before = h.press_count;
    FM_RawDevelop_close(&rd, t);
    for (int i = 0; i < 9; ++i) FM_RawDevelop_step(&rd, h.screen, t += 70);
    assert(h.press_count == before);
    direct.leaving = 0;
    for (int i = 0; i < 2; ++i) FM_RawDevelop_step(&rd, h.screen, t += 10);
    assert(direct.starts == 1 && h.press_count == before);
    direct.done = 1;
    for (int i = 0; i < 3; ++i) FM_RawDevelop_step(&rd, h.screen, t += 10);
    assert(h.press_count == before + 1);
    held.on = 0;
}

int main(void)
{
    test_direct_development_presses_nothing();
    test_held_picture_develops_nothing();
    test_second_jpeg();
    test_refused_store();
    test_create_with_same_tick_release();
    test_one_back_per_screen();
    test_close_waits_for_stock();
    test_abort_releases_key();
    test_edit_coalesce_and_create();
    test_draft_preview_redevelops_for_create();
    test_full_preview_for_zoom();
    test_revert_and_close();
    test_timeout_fails_cleanly();
    test_tools_key_previews_without_create();
    printf("raw-develop-sm: all tests passed\n");
    return 0;
}
