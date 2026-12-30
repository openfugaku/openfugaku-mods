#include "fm_battery_page.h"

#define X_PANEL 61
#define X_TEXT  102
#define W_BAR   580

#define HEALTH_LOW 80
#define RATED_MAH  2200 /* NP-W235 */

#define RGB(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))
#define C_PAGE   RGB(15, 15, 15)
#define C_PANEL  RGB(25, 25, 25)
#define C_LINE   RGB(40, 40, 40)
#define C_INK    RGB(220, 220, 220)
#define C_DIM    RGB(160, 160, 160)
#define C_TRACK  RGB(60, 60, 60)
#define C_WARN   RGB(255, 128, 80)
#define C_RED    RGB(215, 45, 40)
#define C_YELLOW RGB(225, 200, 60)
#define C_GREEN  RGB(70, 175, 60)
#define C_BLUE   RGB(70, 125, 235)

/* Remaining charge over time: at most one sample per 14 s, up to 10 minutes. The caller may offer one
 * whenever new values are in; the extra ones are dropped. */
#define HISTORY ((uint32_t)FM_BATTERY_PAGE_HISTORY)
#define SAMPLE_TICKS 1400u
#define MAX_MINUTES 5999u

#define ESTIMATE_VALID 0x80000000u

static int present(const struct FM_BatteryPack *pack)
{
    return pack->present && pack->full_mah >= 100 && pack->full_mah < 10000 && pack->health != 0 && pack->health <= 100;
}

/* The battery reports both numbers itself. Health must be close to capacity / rated capacity (tested
 * batteries: 93 % and 2084 mAh, 79 % and 1738); one third-party model says 100 % with 1230 mAh. */
static int health_ok(const struct FM_BatteryPack *pack)
{
    const int difference = pack->health - pack->full_mah * 100 / RATED_MAH;
    return difference <= 10 && difference >= -10;
}

static int all_ok(const struct FM_BatteryPageInput *input)
{
    for (int i = 0; i < 3; ++i)
        if (present(&input->pack[i]) && !health_ok(&input->pack[i]))
            return 0;
    return 1;
}

static uint32_t remaining(const struct FM_BatteryPageInput *input)
{
    uint32_t sum = 0;
    for (int i = 0; i < 3; ++i)
        if (present(&input->pack[i]))
            sum += input->pack[i].remaining_mah;
    return sum;
}

/* Charge left by the shown percentage. The battery's own count can be higher (49 % against 37 % on one
 * battery), so time left from that count would not reach zero together with the percentage. */
static uint32_t usable(const struct FM_BatteryPageInput *input, uint32_t *percent)
{
    uint32_t full = 0, left = 0;
    for (int i = 0; i < 3; ++i) {
        const struct FM_BatteryPack *pack = &input->pack[i];
        if (present(pack)) {
            full += pack->full_mah;
            left += (uint32_t)pack->full_mah * (pack->percent > 100 ? 100u : pack->percent);
        }
    }
    *percent = full ? (left + full / 2u) / full : 0u;
    return left / 100u;
}

static void publish(struct FM_BatteryPageState *state, uint32_t value)
{
    __atomic_store_n(&state->estimate, value, __ATOMIC_RELEASE);
}

void FM_BatteryPage_sample(struct FM_BatteryPageState *state, const struct FM_BatteryPageInput *input)
{
    const uint32_t now = input->ticks_10ms, left = remaining(input);
    /* New battery or USB power: the old drain no longer applies. */
    if (input->usb_power || left == 0u || left > state->last_remaining + 2u ||
        left + 50u < state->last_remaining)
        state->count = state->head = 0u;
    state->last_remaining = left;
    if (input->usb_power || left == 0u) {
        publish(state, 0u);
        return;
    }
    if (state->count == 0u ||
        now - state->history[(state->head + HISTORY - 1u) % HISTORY].ticks >= SAMPLE_TICKS) {
        state->history[state->head].ticks = now;
        state->history[state->head].remaining = left;
        state->head = (state->head + 1u) % HISTORY;
        if (state->count < HISTORY)
            ++state->count;
    }
    const uint32_t oldest = state->count < HISTORY ? 0u : state->head;
    const uint32_t elapsed = now - state->history[oldest].ticks, before = state->history[oldest].remaining;
    const uint32_t used = before > left ? before - left : 0u;
    if (used >= 3u && elapsed >= SAMPLE_TICKS) {
        uint32_t percent;
        const uint64_t minutes = (uint64_t)usable(input, &percent) * elapsed / ((uint64_t)used * 6000u);
        publish(state, ESTIMATE_VALID | (minutes > MAX_MINUTES ? MAX_MINUTES : (uint32_t)minutes));
    } else if (state->count < 2u) {
        publish(state, 0u);
    }
}

static char *put_string(char *p, const char *string)
{
    while (*string)
        *p++ = *string++;
    *p = 0;
    return p;
}

static char *put_number(char *p, uint32_t value)
{
    char digits[10];
    int n = 0;
    do {
        digits[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (n)
        *p++ = digits[--n];
    *p = 0;
    return p;
}

/* Health scale: red to 20 %, yellow to 50 %, green to HEALTH_LOW, blue above. Longest first, so the
 * colors meet without gaps; `ticks` cuts it into tenths. */
static void health_bar(const struct FM_BatteryPageCanvas *canvas, int x, int y, int w, int h, int percent, int ticks)
{
    static const struct { int to; uint32_t rgb; } zone[4] = {
        {100, C_BLUE}, {HEALTH_LOW, C_GREEN}, {50, C_YELLOW}, {20, C_RED},
    };
    canvas->box(x, y, w, h, C_TRACK);
    for (int i = 0; i < 4; ++i)
        if (i == 3 || percent > zone[i + 1].to)
            canvas->box(x, y, w * (percent < zone[i].to ? percent : zone[i].to) / 100, h, zone[i].rgb);
    for (int i = 1; ticks && i < 10; ++i)
        canvas->box(x + w * i / 10 - 1, y, 4, h, C_PANEL);
}

/* "37% / 2H 05M", "33% / 30 MIN"; right edge at `right`. */
static void time_left(const struct FM_BatteryPageState *state, const struct FM_BatteryPageInput *input,
                      const struct FM_BatteryPageCanvas *canvas, int right, int y)
{
    char b[32], *p = b;
    uint32_t percent;
    const uint32_t published = __atomic_load_n(&state->estimate, __ATOMIC_ACQUIRE);
    usable(input, &percent);
    if (percent) {
        p = put_number(p, percent);
        p = put_string(p, "% / ");
    }
    if (input->usb_power) {
        p = put_string(p, "USB POWER");
    } else if (!all_ok(input) || !(published & ESTIMATE_VALID)) {
        p = put_string(p, "--");
    } else {
        const uint32_t minutes = published & ~ESTIMATE_VALID;
        if (minutes < 60u) {
            p = put_number(p, minutes);
            p = put_string(p, " MIN");
        } else {
            p = put_number(p, minutes / 60u);
            p = put_string(p, minutes % 60u < 10u ? "H 0" : "H ");
            p = put_number(p, minutes % 60u);
            p = put_string(p, "M");
        }
    }
    /* A character advances half the scaled font width + 2 layout units. */
    const int layout_w = input->layout_w >= 320 && input->layout_w <= 1920 ? input->layout_w : 640;
    const int advance = 28 * layout_w / 720 / 2 + 2;
    canvas->text(right - (int)(p - b) * advance * 720 / layout_w, y, b, 28u, C_INK);
}

static void draw_single(const struct FM_BatteryPack *pack, const struct FM_BatteryPageCanvas *canvas)
{
    char b[40], *p;
    canvas->text(X_TEXT, 92, "CAPACITY AT FULL", 26u, C_DIM);
    if (!present(pack)) {
        canvas->text(X_TEXT, 146, "--", 80u, C_INK);
        return;
    }
    p = put_number(b, pack->full_mah);
    canvas->text(X_TEXT, 146, b, 80u, C_INK);
    canvas->text(X_TEXT + (int)(p - b) * 42 + 16, 182, "mAh", 40u, C_DIM);
    if (!health_ok(pack)) {
        /* One such battery (1230 mAh, 100 %) also counts charge almost 3 times too slowly. */
        canvas->text(X_TEXT, 268, "BATTERY DATA UNRELIABLE", 26u, C_WARN);
        return;
    }
    const int low = pack->health < HEALTH_LOW;
    health_bar(canvas, X_TEXT, 268, W_BAR, 18, pack->health, 1);
    p = put_string(b, "BATTERY HEALTH ");
    p = put_number(p, pack->health);
    put_string(p, low ? "% - LOW" : "%");
    canvas->text(X_TEXT, 308, b, 26u, low ? C_WARN : C_DIM);
}

static void draw_row(const struct FM_BatteryPack *pack, const char *name, int y,
                     const struct FM_BatteryPageCanvas *canvas)
{
    char b[40];
    const int ok = present(pack);
    canvas->text(X_TEXT, y + 30, name, 28u, ok ? C_INK : C_TRACK);
    if (!ok) {
        canvas->text(320, y + 30, "NO BATTERY", 28u, C_TRACK);
        return;
    }
    put_string(put_number(b, pack->full_mah), " mAh");
    canvas->text(320, y + 18, b, 28u, C_INK);
    if (!health_ok(pack)) {
        canvas->text(608, y + 18, "--%", 28u, C_DIM);
        return;
    }
    put_string(put_number(b, pack->health), "%");
    canvas->text(608, y + 18, b, 28u, pack->health < HEALTH_LOW ? C_WARN : C_INK);
    health_bar(canvas, 320, y + 64, 362, 10, pack->health, 0);
}

/* The tab bar (x < X_PANEL) and header (y < 60) stay the camera's own. */
void FM_BatteryPage_draw(const struct FM_BatteryPageState *state, const struct FM_BatteryPageInput *input,
                         const struct FM_BatteryPageCanvas *canvas)
{
    canvas->box(X_PANEL, 60, 720 - X_PANEL, 383, C_PANEL);
    canvas->box(X_PANEL, 60, 720 - X_PANEL, 2, C_LINE);
    canvas->box(X_PANEL, 394, 720 - X_PANEL, 2, C_LINE);

    if (!present(&input->pack[1]) && !present(&input->pack[2])) {
        draw_single(&input->pack[0], canvas);
    } else {
        draw_row(&input->pack[0], "BODY", 66, canvas);
        draw_row(&input->pack[1], "GRIP L", 174, canvas);
        draw_row(&input->pack[2], "GRIP R", 282, canvas);
    }
    canvas->text(X_TEXT, 405, "TIME LEFT", 28u, C_INK);
    time_left(state, input, canvas, X_TEXT + W_BAR, 405);

    /* The camera's own hint does not show once this page is drawn. */
    canvas->box(X_PANEL, 444, 720 - X_PANEL, 36, C_PAGE);
    canvas->box(522, 450, 58, 25, C_DIM);
    canvas->text(527, 452, "BACK", 21u, C_PAGE);
    canvas->text(587, 451, "EXIT", 23u, C_DIM);
}
