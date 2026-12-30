#include "x70_image_registration.h"

static int buffer(const struct x70_registration_buffer *b, unsigned int needed)
{
    return b->address >= 0x00100000u && b->address < 0x20000000u &&
        !(b->address & 7) && needed && b->bytes >= needed &&
        b->bytes <= 0x20000000u - b->address;
}
static int overlap(const struct x70_registration_buffer *a,
    const struct x70_registration_buffer *b)
{
    return a->address < b->address + b->bytes && b->address < a->address + a->bytes;
}
static int plane(const struct x70_registration_plane *p)
{
    return p->width >= 4 && p->width <= 8192 && !(p->width & 3) &&
        p->height >= 4 && p->height <= 8192 &&
        buffer(&p->storage, p->width * p->height * 2);
}
static int tuning(unsigned int selection, unsigned int flags,
    unsigned int gain_x, unsigned int gain_y, const unsigned int *thresholds)
{
    return selection <= 15 && flags <= 15 && gain_x <= 4095 && gain_y <= 4095 &&
        thresholds[0] <= 7 && thresholds[1] <= 15 && thresholds[2] <= 31;
}
int x70_registration_matching_options_valid(const struct x70_registration_matching_options *);
int x70_registration_matching_area_valid(const struct x70_registration_matching_options *,unsigned int,unsigned int);
int x70_registration_prepare_detection(const struct x70_registration_detect_request *r,
    struct x70_registration_detect_packet *packet)
{
    struct x70_registration_detect_packet value = {{0}};
    const struct x70_registration_detection_options *o;
    unsigned int *w = value.words, count;
    if (!r || !packet || !r->generation || !plane(&r->source)) return X70_REGISTRATION_INVALID;
    o = &r->options;
    if (!o->columns || o->columns > 64 || !o->rows || o->rows > 64 ||
        o->columns * o->rows > X70_REGISTRATION_MAX_POINTS ||
        !o->window_width || o->window_width > 256 || !o->window_height || o->window_height > 256 ||
        !o->step_x || o->step_x > 4096 || !o->step_y || o->step_y > 4096 ||
        o->origin_x > 8191 || o->origin_y > 8191 ||
        o->origin_x + (o->columns - 1) * o->step_x + o->window_width > r->source.width ||
        o->origin_y + (o->rows - 1) * o->step_y + o->window_height > r->source.height ||
        !tuning(o->selection, o->flags, o->gain_x, o->gain_y, o->thresholds) ||
        o->division > 3 || o->metric[0] > 1023 || o->metric[1] > 63)
        return X70_REGISTRATION_INVALID;
    count = o->columns * o->rows;
    if (!buffer(&r->output, count * 8) || overlap(&r->source.storage, &r->output))
        return X70_REGISTRATION_INVALID;
    w[0] = r->source.width; w[1] = r->source.height;
    w[2] = r->source.storage.address; w[3] = r->output.address;
    w[4] = o->columns; w[5] = o->rows; w[6] = o->origin_x; w[7] = o->origin_y;
    w[8] = o->window_width; w[9] = o->window_height; w[10] = o->step_x; w[11] = o->step_y;
    w[12] = o->selection;
    /* Stock flags are four separate bytes, then packed in reverse bit order. */
    w[13] = (o->flags & 1) | ((o->flags & 2) << 7) |
        ((o->flags & 4) << 14) | ((o->flags & 8) << 21);
    w[14] = o->gain_x; w[15] = o->gain_y; w[16] = o->division;
    w[17] = o->thresholds[0]; w[18] = o->thresholds[1]; w[19] = o->thresholds[2];
    w[20] = o->metric[0]; w[21] = o->metric[1]; w[22] = count;
    *packet = value;
    return X70_REGISTRATION_OK;
}
int x70_registration_prepare_matching(const struct x70_registration_match_request *r,
    struct x70_registration_match_packet *packet)
{
    struct x70_registration_match_packet value = {{0}};
    const struct x70_registration_matching_options *o;
    unsigned int *w = value.words, i, j, levels, width, height;
    if (!r || !packet || !r->generation || !r->count || r->count > X70_REGISTRATION_MAX_POINTS)
        return X70_REGISTRATION_INVALID;
    o = &r->options;
    if (!x70_registration_matching_area_valid(o,r->reference[0].width,r->reference[0].height))
        return X70_REGISTRATION_INVALID;
    levels = o->controls[0] + 1;
    width = r->reference[0].width; height = r->reference[0].height;
    if (!buffer(&r->points, r->count * 8) || !buffer(&r->output, r->count * 8) ||
        overlap(&r->points, &r->output)) return X70_REGISTRATION_INVALID;
    for (i = 0; i < 7; ++i) {
        if (i >= levels) {
            if (r->reference[i].storage.address || r->reference[i].storage.bytes ||
                r->reference[i].width || r->reference[i].height ||
                r->frame[i].storage.address || r->frame[i].storage.bytes ||
                r->frame[i].width || r->frame[i].height) return X70_REGISTRATION_INVALID;
            continue;
        }
        if (!plane(&r->reference[i]) || !plane(&r->frame[i]) ||
            r->reference[i].width != width || r->frame[i].width != width ||
            r->reference[i].height != height || r->frame[i].height != height ||
            overlap(&r->reference[i].storage, &r->output) || overlap(&r->frame[i].storage, &r->output) ||
            overlap(&r->reference[i].storage, &r->points) || overlap(&r->frame[i].storage, &r->points))
            return X70_REGISTRATION_INVALID;
        for (j = 0; j < i; ++j)
            if (overlap(&r->reference[i].storage, &r->reference[j].storage) ||
                overlap(&r->frame[i].storage, &r->frame[j].storage)) return X70_REGISTRATION_INVALID;
        w[2+i] = r->reference[i].storage.address; w[9+i] = r->frame[i].storage.address;
        width = (width + 1) >> 1; height = (height + 1) >> 1;
    }
    w[0] = r->reference[0].width; w[1] = r->reference[0].height;
    w[16] = r->points.address; w[17] = r->output.address; w[18] = o->selection;
    w[19] = (o->flags & 1) | ((o->flags & 2) << 7) |
        ((o->flags & 4) << 14) | ((o->flags & 8) << 21);
    w[20] = o->gain_x; w[21] = o->gain_y;
    for (i = 0; i < 3; ++i) w[23+i] = o->thresholds[i];
    for (i = 0; i < 16; ++i) w[26+i] = o->controls[i];
    w[42] = r->count;
    *packet = value;
    return X70_REGISTRATION_OK;
}

/* Shared by both checked packet builders. Addresses and geometry are filled
 * independently because native reduced images do not halve their pitch. */
int x70_registration_matching_options_valid(const struct x70_registration_matching_options *o)
{
    static const unsigned int limits[16]={6,15,15,15,15,15,15,15,63,255,511,255,255,15,511,16383};
    unsigned int i;
    if(!tuning(o->selection,o->flags,o->gain_x,o->gain_y,o->thresholds))return 0;
    for(i=0;i<16;i++)if(o->controls[i]>limits[i])return 0;
    return 1;
}
int x70_registration_matching_area_valid(const struct x70_registration_matching_options *o,
    unsigned int width,unsigned int height)
{
    unsigned int margin;
    if(!x70_registration_matching_options_valid(o))return 0;
    margin=o->controls[X70_REGISTRATION_MATCH_BORDER_MARGIN_INDEX];
    return width>2*margin && height>2*margin;
}
