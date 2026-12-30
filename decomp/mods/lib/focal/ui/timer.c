#include "focal_timer.h"
#include "ui_internal.h"
#include "fm_elapsed.h"

struct Focal_Timer {
    double started_ms;
    unsigned int delay_ms;
    void (*expired)(void *);
    void *context;
    uint16_t layer;
};

static int tick(void *state, uint16_t layer, double now_ms)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_Timer *timer = state;
    (void)ui;
    if (!timer->expired) return 0;
    if (FM_Elapsed_sinceMs(now_ms, timer->started_ms) < timer->delay_ms) {
        /* Nothing shows until it expires: no frame until then. */
        Focal_startMotionAt(layer, timer->started_ms + timer->delay_ms);
        return 0;
    }
    void (*expired)(void *) = timer->expired;
    timer->expired = 0;
    expired(timer->context);
    return 0;
}

static int place(void *state, uint16_t layer, double now_ms)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_Timer *timer = state;
    (void)ui;
    (void)now_ms;
    timer->layer = layer;
    if (timer->expired) Focal_startMotion(layer);
    return 0;
}

void Focal_Timer(Clay_ElementId id)
{
    struct Focal_Timer *timer = 0;
    FOCAL_COMPONENT(Timer) {
        FOCAL_KEYED(id.id) {
            timer = FOCAL_STATE(struct Focal_Timer);
        }
    }
    if (!timer) return;
    FOCAL_LAYER(id, .floating = {.attachTo = CLAY_ATTACH_TO_PARENT}) {}
    Focal_own(id.id, 0, tick, place, timer);
}

static struct Focal_Timer *timer_at(uint32_t id)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    uint16_t layer = Focal_Layer_find(ui->tree, id);
    if (layer == FOCAL_LAYER_NONE || ui->owners[layer].id != id ||
        ui->owners[layer].move != tick) return 0;
    return ui->owners[layer].state;
}

void Focal_Timer_start(uint32_t id,
                         double now_ms, unsigned int delay_ms,
                         void (*expired)(void *), void *context)
{
    struct Focal_Timer *timer = timer_at(id);
    if (!timer) return;
    timer->started_ms = now_ms;
    timer->delay_ms = delay_ms;
    timer->expired = expired;
    timer->context = context;
    Focal_startMotion(timer->layer);
}

void Focal_Timer_cancel(uint32_t id)
{
    struct Focal_Timer *timer = timer_at(id);
    if (timer) timer->expired = 0;
}
