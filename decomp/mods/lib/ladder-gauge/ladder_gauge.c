#include "fm_ladder_gauge.h"

static uint16_t largest(uint16_t a, uint16_t b)
{
    return a > b ? a : b;
}

/* Rows from the middle of the box to the middle of a box at reach: the
 * tallest box still ends inside, end_space rows from the edge. */
static int travel(const struct FM_LadderGauge *gauge)
{
    return (gauge->height - largest(gauge->tick_height, gauge->marker_height)) / 2 - gauge->end_space;
}

/* The middle row of a box at value, rounded to the nearest row. */
static int middle(const struct FM_LadderGauge *gauge, int value)
{
    int rows = value * travel(gauge), reach = gauge->reach;
    int offset = rows >= 0 ? (2 * rows + reach) / (2 * reach) : -((-2 * rows + reach) / (2 * reach));
    return gauge->height / 2 - offset;
}

static struct FM_LadderGaugeBox centered(const struct FM_LadderGauge *gauge, int value, uint16_t width,
                                         uint16_t height)
{
    return (struct FM_LadderGaugeBox){
        .left = (int16_t)((gauge->width - width) / 2),
        .top = (int16_t)(middle(gauge, value) - height / 2),
        .width = width,
        .height = height,
    };
}

/* Rows the arrow takes from the marker's edge to its tip. */
static int arrow_rows(const struct FM_LadderGauge *gauge)
{
    return gauge->arrow_gap + gauge->arrow_bars * gauge->arrow_bar_height;
}

bool FM_LadderGauge_valid(const struct FM_LadderGauge *gauge)
{
    if (gauge->height > INT16_MAX || gauge->width > INT16_MAX ||
        2 * gauge->end_space + largest(gauge->tick_height, gauge->marker_height) >= gauge->height)
        return false;
    /* The arrow fits between the marker at the end and the box's edge; each
     * bar is narrower than the one before and none is empty. */
    if (gauge->arrow_bars &&
        (!gauge->arrow_bar_height || gauge->arrow_width > gauge->width || gauge->arrow_width < gauge->arrow_bars ||
         (gauge->height - gauge->marker_height) / 2 - travel(gauge) < arrow_rows(gauge)))
        return false;
    return gauge->reach > 0 && gauge->tick_every > 0 && gauge->tick_every <= gauge->reach &&
           gauge->tick_width && gauge->tick_height && gauge->zero_width && gauge->marker_width &&
           gauge->marker_height && gauge->tick_width <= gauge->width && gauge->zero_width <= gauge->width &&
           gauge->marker_width <= gauge->width && gauge->tick_height <= gauge->height &&
           gauge->marker_height <= gauge->height;
}

int FM_LadderGauge_tickCount(const struct FM_LadderGauge *gauge)
{
    return gauge->reach / gauge->tick_every;
}

struct FM_LadderGaugeBox FM_LadderGauge_tick(const struct FM_LadderGauge *gauge, int tick)
{
    return centered(gauge, tick * gauge->tick_every, tick ? gauge->tick_width : gauge->zero_width,
                    gauge->tick_height);
}

struct FM_LadderGaugeBox FM_LadderGauge_marker(const struct FM_LadderGauge *gauge, int value)
{
    if (value > gauge->reach)
        value = gauge->reach;
    if (value < -gauge->reach)
        value = -gauge->reach;
    return centered(gauge, value, gauge->marker_width, gauge->marker_height);
}

int FM_LadderGauge_beyond(const struct FM_LadderGauge *gauge, int value)
{
    return value > gauge->reach ? 1 : value < -gauge->reach ? -1 : 0;
}

struct FM_LadderGaugeBox FM_LadderGauge_arrow(const struct FM_LadderGauge *gauge, int side, int bar)
{
    struct FM_LadderGaugeBox marker = FM_LadderGauge_marker(gauge, side > 0 ? gauge->reach : -gauge->reach);
    uint16_t width = (uint16_t)(gauge->arrow_width * (gauge->arrow_bars - bar) / gauge->arrow_bars);
    int offset = gauge->arrow_gap + (bar + 1) * gauge->arrow_bar_height;
    int top = side > 0 ? marker.top - offset : marker.top + marker.height + offset - gauge->arrow_bar_height;
    return (struct FM_LadderGaugeBox){
        .left = (int16_t)((gauge->width - width) / 2),
        .top = (int16_t)top,
        .width = width,
        .height = gauge->arrow_bar_height,
    };
}
