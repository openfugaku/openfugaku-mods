/* Movie live view provider, X-T4 2.12. arch/arm32/hooks.S has the sites. */
#include <stdint.h>

#include "x70mod.h"
#include "fm_event.h"
#include "../include/fm_movie_view.h"

FM_EVENT_DEFINE(FM_MovieViewModeRead);
FM_EVENT_DEFINE(FM_MovieViewMarginAsked);
FM_EVENT_DEFINE(FM_MovieViewGridAsked);

/* The sensor mode table: a pair of mode bytes per exposure program group. */
#define MODE_PAIRS 0x0260fc3cu

uint32_t FM_MovieViewXp4_modePairs(uint32_t index);
uint32_t FM_MovieViewXp4_modePairs(uint32_t index)
{
    FM_MovieViewModeRead_emit(&(struct FM_MovieViewModeRead){index});
    return MODE_PAIRS;
}

uint32_t FM_MovieViewXp4_margin(uint32_t columns);
uint32_t FM_MovieViewXp4_margin(uint32_t columns)
{
    FM_MovieViewMarginAsked_emit(&(struct FM_MovieViewMarginAsked){&columns});
    return columns;
}

/* The drawing library asks stock where the picture is on the screen, for a given shape: 1 is 3:2, 2 is 16:9. In movie
 * mode it always asks for 16:9. The grids are drawn from the answer.
 *
 * HD FRAMING names the 16:9 shape itself, in photo mode too: its two lines mark the 16:9 part, so those requests stay.
 * The focus frame uses the same function. Its requests stay as they are: movie mode has 25 by 13 focus areas (photo mode
 * 25 by 17), all inside the 16:9 part, which has the same center and scale. */
struct request { uint8_t screen[8]; uint8_t shape; };
enum { SHAPE_3_2 = 1, SHAPE_16_9 = 2, SHAPE_OF_THE_MODE = 0xff, MODE_MOVIE = 0x2d };
extern const volatile uint8_t input_record_mode;

/* The calls in the drawing library that lead from the grids to the site. A frame holds the return address, below it the
 * caller's frame and above it the fifth argument. The monitor and the viewfinder have their own function for the grids.
 * They and their variants for other layouts lie between GRIDS_START and GRIDS_END. */
#define RETURN_TO_SCALED_AREA 0x039a95c8u
#define RETURN_TO_SHAPE_AREA 0x039bf244u
#define GRIDS_START 0x03c32ef4u
#define GRIDS_END 0x03c35de0u

static const uint32_t *callerFrame(const uint32_t *frame) { return (const uint32_t *)frame[-1]; }

static int gridAsks(const uint32_t *frame)
{
    const struct request *asked;

    if (frame[0] != RETURN_TO_SCALED_AREA) return 0;
    frame = callerFrame(frame);
    if (frame[0] != RETURN_TO_SHAPE_AREA) return 0;
    frame = callerFrame(frame);
    asked = (const struct request *)frame[1];
    frame = callerFrame(frame);
    return frame[0] >= GRIDS_START && frame[0] < GRIDS_END && asked && asked->shape == SHAPE_OF_THE_MODE;
}

void FM_MovieViewXp4_picture(struct request *request, const uint32_t *frame);
void FM_MovieViewXp4_picture(struct request *request, const uint32_t *frame)
{
    int is32 = 0;

    if (request->shape != SHAPE_16_9 || input_record_mode != MODE_MOVIE || !gridAsks(frame)) return;
    FM_MovieViewGridAsked_emit(&(struct FM_MovieViewGridAsked){&is32});
    if (is32) request->shape = SHAPE_3_2;
}
