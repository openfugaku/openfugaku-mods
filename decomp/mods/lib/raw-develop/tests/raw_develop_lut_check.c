#include "fm_raw_develop.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { LUT_KEY = FM_RAWDEV_FILM_LUT_FIRST + 3 };

struct fake_host {
    enum FM_RawDevelopScreen screen;
    struct FM_RawDevelopParams params;
    struct FM_RawDevelopParams as_shot;
    int ready;                  /* 1 ready, 0 pending, -1 unavailable */
    int ready_calls, fallback_calls, apply_calls, press_count;
    uint32_t fallback_reason;
    enum FM_RawDevelopKey last_press;
};

static void fake_press(void *ctx, enum FM_RawDevelopKey key)
{
    struct fake_host *h = (struct fake_host *)ctx;
    h->last_press = key;
    ++h->press_count;
    if (key == FM_RAWDEV_KEY_Q && h->screen == FM_RAWDEV_SCREEN_RAW_LIST)
        h->screen = FM_RAWDEV_SCREEN_PROCESSING;
}

static void fake_release(void *ctx, enum FM_RawDevelopKey key) { (void)ctx; (void)key; }

static void fake_read(void *ctx, struct FM_RawDevelopParams *out)
{
    struct fake_host *h = (struct fake_host *)ctx;
    *out = h->params;
}

static void fake_apply(void *ctx, const struct FM_RawDevelopParams *desired,
                       const struct FM_RawDevelopParams *applied)
{
    struct fake_host *h = (struct fake_host *)ctx;
    (void)applied;
    h->params = *desired;
    ++h->apply_calls;
}

static int fake_ready(void *ctx, const struct FM_RawDevelopParams *applied)
{
    struct fake_host *h = (struct fake_host *)ctx;
    (void)applied;
    ++h->ready_calls;
    return h->ready;
}

static void fake_fallback(void *ctx, struct FM_RawDevelopParams *params)
{
    struct fake_host *h = (struct fake_host *)ctx;
    ++h->fallback_calls;
    params->film = 0;
}

static void init_pair(struct FM_RawDevelop *rd, struct fake_host *h)
{
    memset(h, 0, sizeof(*h));
    h->screen = FM_RAWDEV_SCREEN_FRAME;
    h->as_shot.film = 0;
    h->as_shot.push_pull = 6;
    h->as_shot.grain = 2;
    h->as_shot.highlight = 4;
    h->as_shot.shadow = 4;
    h->as_shot.color = 4;
    h->as_shot.sharpness = 4;
    h->as_shot.nr = 4;
    h->as_shot.clarity = 5;
    h->params = h->as_shot;
    struct FM_RawDevelopOps ops = {
        .context = h,
        .press_key = fake_press,
        .release_key = fake_release,
        .read_params = fake_read,
        .apply_params = fake_apply,
        .ready_to_develop = fake_ready,
        .fallback_params = fake_fallback,
    };
    FM_RawDevelop_init(rd, &ops);
}

static void reach_submit(struct FM_RawDevelop *rd, struct fake_host *h, uint32_t *t)
{
    FM_RawDevelop_open(rd, 100, 1);
    h->screen = FM_RAWDEV_SCREEN_RAW_LIST;
    FM_RawDevelop_step(rd, h->screen, 120);
    assert(rd->phase == FM_RAWDEV_READY);
    struct FM_RawDevelopParams p = rd->desired;
    p.film = LUT_KEY;
    FM_RawDevelop_setParams(rd, &p);
    FM_RawDevelop_step(rd, h->screen, 140);
    assert(rd->phase == FM_RAWDEV_PREVIEW_SUBMIT);
    *t = 160;
}

static void test_wait_then_ready(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t;
    init_pair(&rd, &h);
    h.ready = 0;
    reach_submit(&rd, &h, &t);
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(h.apply_calls == 1);
    assert(rd.waiting_ready && rd.phase == FM_RAWDEV_PREVIEW_SUBMIT);
    assert(h.last_press != FM_RAWDEV_KEY_Q);
    FM_RawDevelop_step(&rd, h.screen, t + 200);
    assert(rd.phase == FM_RAWDEV_PREVIEW_SUBMIT && h.last_press != FM_RAWDEV_KEY_Q);
    h.ready = 1;
    FM_RawDevelop_step(&rd, h.screen, t + 400);
    assert(rd.phase == FM_RAWDEV_DEVELOPING);
    assert(h.last_press == FM_RAWDEV_KEY_Q);
    assert(!rd.params_fallback && h.fallback_calls == 0);
    assert(rd.applied.film == LUT_KEY);
}

static void test_timeout_falls_back(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t;
    init_pair(&rd, &h);
    h.ready = 0;
    reach_submit(&rd, &h, &t);
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(rd.waiting_ready && rd.phase == FM_RAWDEV_PREVIEW_SUBMIT);
    FM_RawDevelop_step(&rd, h.screen, t + 4999);
    assert(rd.phase == FM_RAWDEV_PREVIEW_SUBMIT && h.fallback_calls == 0);
    FM_RawDevelop_step(&rd, h.screen, t + 5000);
    assert(h.fallback_calls == 1);
    assert(rd.params_fallback == 1 && rd.fallback_reason == 2);
    assert(rd.desired.film == 0 && rd.applied.film == 0);
    assert(rd.phase == FM_RAWDEV_DEVELOPING);
    assert(h.last_press == FM_RAWDEV_KEY_Q);
}

static void test_unavailable_falls_back(void)
{
    struct FM_RawDevelop rd;
    struct fake_host h;
    uint32_t t;
    init_pair(&rd, &h);
    h.ready = -1;
    reach_submit(&rd, &h, &t);
    FM_RawDevelop_step(&rd, h.screen, t);
    assert(h.fallback_calls == 1);
    assert(rd.params_fallback == 1 && rd.fallback_reason == 1);
    assert(rd.desired.film == 0 && rd.applied.film == 0);
    assert(rd.phase == FM_RAWDEV_DEVELOPING);
    assert(h.last_press == FM_RAWDEV_KEY_Q);
}

static void test_lut_amount_params_and_key(void)
{
    struct FM_RawDevelopParams a = {.film = LUT_KEY, .lut_amount = 100, .push_pull = 6, .grain = 2,
        .highlight = 4, .shadow = 4, .color = 4, .sharpness = 4, .nr = 4, .clarity = 5};
    struct FM_RawDevelopParams b = a;
    assert(FM_RawDevelop_paramsEqual(&a, &b));
    assert(FM_RawDevelop_pictureKey(&a, 0x1234) == FM_RawDevelop_pictureKey(&b, 0x1234));
    b.lut_amount = 70;
    assert(!FM_RawDevelop_paramsEqual(&a, &b));
    assert(FM_RawDevelop_pictureKey(&a, 0x1234) != FM_RawDevelop_pictureKey(&b, 0x1234));
    assert(FM_RawDevelop_pictureKey(&a, 0x1234) != FM_RawDevelop_pictureKey(&a, 0x1235));
    assert(FM_RawDevelop_pictureKey(&a, 0) != 0);
    assert(FM_RawDevelop_pictureKey(&b, 0) != 0);
}

int main(void)
{
    test_wait_then_ready();
    test_timeout_falls_back();
    test_unavailable_falls_back();
    test_lut_amount_params_and_key();
    printf("raw-develop-lut: all tests passed\n");
    return 0;
}
