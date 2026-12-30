#include "fm_crop_composition.h"
#include "fm_aspect_margins.h"
#include <assert.h>
#include <limits.h>
#include <string.h>

static void rect(struct FM_crop_rect r, unsigned int x, unsigned int y,
                 unsigned int w, unsigned int h)
{
    assert(r.left == x && r.top == y && r.width == w && r.height == h);
}
static void inside(struct FM_crop_rect inner, struct FM_crop_rect outer)
{
    assert(inner.width && inner.height && inner.left >= outer.left && inner.top >= outer.top);
    assert(inner.left + inner.width <= outer.left + outer.width);
    assert(inner.top + inner.height <= outer.top + outer.height);
}
static void aspect_alignment(void)
{
    struct FM_crop_rect frame = {0, 0, 7728, 5152};
    struct FM_crop_rect dimensions = frame, margins = frame;
    assert(FM_aspect_fit(&dimensions, 65, 24, 16, 8));
    assert(FM_aspect_fit_margins(&margins, 6500, 2400, 64, 8));
    rect(dimensions, 0, 1148, 7728, 2856);
    rect(margins, 0, 1148, 7728, 2856);

    dimensions = margins = frame;
    assert(FM_aspect_fit(&dimensions, 7, 6, 16, 8));
    assert(FM_aspect_fit_margins(&margins, 7, 6, 64, 8));
    rect(dimensions, 856, 0, 6016, 5152);
    rect(margins, 896, 32, 5936, 5088);

    /* Equal ratios keep an unaligned margin window. The dimension rule
     * rounds the last row down when rounding up would exceed the frame. */
    dimensions = margins = (struct FM_crop_rect){8, 4, 30, 20};
    assert(FM_aspect_fit(&dimensions, 3, 2, 16, 8));
    assert(FM_aspect_fit_margins(&margins, 3, 2, 64, 8));
    rect(dimensions, 8, 6, 30, 16);
    rect(margins, 8, 4, 30, 20);
    assert(!FM_aspect_fit_margins(&margins, 1, 1, 64, 8));
    rect(margins, 8, 4, 30, 20);
    assert(FM_aspect_nearest(16384u * 65535, 65535, 256) == 16384);
}
/* Whether equal borders of a landscape picture would be coarser than the chosen border itself. */
static int near_square(struct FM_crop_rect r, unsigned int step, unsigned int thousandths)
{
    return (unsigned long long)r.height * step >
           (unsigned long long)(r.width * thousandths / 1000 & ~1u) * (r.width - r.height);
}
static void geometry(void)
{
    const unsigned int aspects[][2] = {{17,6},{65,24},{239,100},{47,20},{37,20},{7,6},{220,100}};
    const unsigned int heights[] = {2728,2856,3232,3288,4176,5088,3512};
    const unsigned int factors[] = {100,125,140,160,200};
    const unsigned int squeezes[] = {100,125,133,150,160,180,200};
    const unsigned int borders[] = {0,30,60,100};
    const unsigned int sizes[][2] = {{7728,5152},{5472,3648},{3888,2592},
                                    {6240,4160},{4416,2944},{3120,2080},{640,480}};
    struct FM_crop_alignment a = {64,8};
    struct FM_crop_composition s = {0,0,100,100,0};
    struct FM_crop_layout g;
    assert(FM_crop_compose(7728,5152,a,&s,&g));
    rect(g.picture,0,0,7728,5152);
    assert(g.output_height == 5152);
    for (unsigned int n=0; n<7; ++n) {
        s.aspect_width=aspects[n][0]; s.aspect_height=aspects[n][1];
        assert(FM_crop_compose(7728,5152,a,&s,&g));
        if (n==5) rect(g.picture,896,32,5936,5088);
        else rect(g.picture,0,((5152-heights[n])/2)&~1u,7728,heights[n]);
    }
    s=(struct FM_crop_composition){17,6,125,100,0};
    assert(FM_crop_compose(7728,5152,a,&s,&g));
    rect(g.picture,768,1484,6192,2184);
    s=(struct FM_crop_composition){0,0,100,100,30};
    assert(FM_crop_compose(7728,5152,a,&s,&g));
    rect(g.picture,0,0,7728,5152);
    rect(g.window,128,0,7472,5152);
    rect(g.photo,384,256,6960,4640);
    /* The 26 MP bodies' L, M and S, as emulated X-M5 1.30 stills saved them. */
    s=(struct FM_crop_composition){0,0,140,100,0};
    assert(FM_crop_compose(6240,4160,a,&s,&g)); rect(g.window,896,596,4448,2968);
    assert(FM_crop_compose(4416,2944,a,&s,&g)); rect(g.window,640,428,3136,2088);
    assert(FM_crop_compose(3120,2080,a,&s,&g)); rect(g.window,448,300,2224,1480);
    s=(struct FM_crop_composition){0,0,100,100,60};
    assert(FM_crop_compose(6240,4160,a,&s,&g));
    rect(g.window,192,0,5856,4160);
    rect(g.photo,576,384,5088,3392);
    /* All named/custom aspects, zoom options, desqueeze options and matte
     * widths at 40 MP and 26 MP L/M/S and preview size. Matte colors share this geometry. */
    for (unsigned int z=0; z<7; ++z)
    for (unsigned int n=0; n<7; ++n)
    for (unsigned int f=0; f<5; ++f)
    for (unsigned int d=0; d<7; ++d)
    for (unsigned int b=0; b<4; ++b) {
        unsigned int w=sizes[z][0], h=sizes[z][1];
        a=(struct FM_crop_alignment){z==6?2:64,z==6?2:8};
        s=(struct FM_crop_composition){aspects[n][0],aspects[n][1],factors[f],squeezes[d],borders[b]};
        assert(FM_crop_compose(w,h,a,&s,&g));
        inside(g.picture,(struct FM_crop_rect){0,0,w,h});
        inside(g.window,g.picture); inside(g.photo,g.window);
        assert(g.picture.left % a.left == 0 && g.picture.top % 2 == 0);
        assert(g.window.left % a.left == 0 && g.window.top % 2 == 0);
        assert(g.picture.height % a.height == 0);
        assert(g.output_height && g.output_height <= g.window.height);
        if (d) {
            /* Two-stage rounding has at most half a row step plus one
             * pixel error compared with the rational ideal. */
            unsigned int actual=g.output_height*squeezes[d], ideal=g.window.height*100;
            unsigned int error=actual>ideal?actual-ideal:ideal-actual;
            assert(error <= (a.height/2+1)*squeezes[d]);
        }
        if (b) {
            unsigned int left=g.photo.left-g.window.left;
            unsigned int top=g.photo.top-g.window.top;
            unsigned int right=g.window.width-g.photo.width-left;
            unsigned int bottom=g.window.height-g.photo.height-top;
            assert(left==right && bottom>=top && bottom-top<=2);
            assert((left>top?left-top:top-left)<=2 + (near_square(g.picture,a.left,borders[b]) ? a.left/2 : 0));
            /* Photo retains the framed picture's ratio to rounding. */
            unsigned int p=g.photo.width*g.picture.height, q=g.photo.height*g.picture.width;
            assert((p>q?p-q:q-p)<=g.picture.width);
        }
    }
}
/* A matte never costs the chosen shape, and its three widths stay three borders, in every shape
 * the X-Processor 5 bodies offer and in portrait ones. */
static void every_matte_shape(void)
{
    static const unsigned int shapes[][2] = {{0,0},{17,6},{65,24},{239,100},{235,100},{185,100},{16,9},
                                             {4,3},{5,4},{7,6},{1,1},{6,7},{4,5},{2,3},{9,16}};
    static const unsigned int sizes[][2] = {{7728,5152},{5472,3648},{3888,2592},{6240,4160},{4416,2944},{3120,2080}};
    static const unsigned int borders[] = {30,60,100}, zooms[] = {100,140,200};
    const struct FM_crop_alignment a = {64,8};
    for (unsigned int z=0; z<6; ++z)
    for (unsigned int n=0; n<sizeof shapes/sizeof shapes[0]; ++n)
    for (unsigned int f=0; f<3; ++f) {
        unsigned int before=0;
        for (unsigned int b=0; b<3; ++b) {
            struct FM_crop_composition s={shapes[n][0],shapes[n][1],zooms[f],100,0};
            struct FM_crop_layout plain, g;
            assert(FM_crop_compose(sizes[z][0],sizes[z][1],a,&s,&plain));
            s.matte_border=borders[b];
            assert(FM_crop_compose(sizes[z][0],sizes[z][1],a,&s,&g));
            assert(!memcmp(&g.picture,&plain.picture,sizeof g.picture));
            inside(g.window,g.picture); inside(g.photo,g.window);
            assert(g.window.left%64==0 && g.window.height%8==0 && !(g.photo.left&1) && !(g.photo.width&1));
            unsigned int left=g.photo.left-g.window.left, top=g.photo.top-g.window.top;
            unsigned int right=g.window.width-g.photo.width-left, bottom=g.window.height-g.photo.height-top;
            assert(right>=left && right-left<=2 && bottom>=top && bottom-top<=2);
            assert((left>top?left-top:top-left)<=34);
            /* The photo keeps the shape within one two-pixel step. */
            unsigned int p=g.photo.width*g.picture.height, q=g.photo.height*g.picture.width;
            unsigned int longer=g.picture.width>g.picture.height?g.picture.width:g.picture.height;
            assert((p>q?p-q:q-p)<=longer);
            unsigned int narrow=left<top?left:top, nominal=g.picture.width*borders[b]/1000;
            unsigned int shorter=g.picture.width<g.picture.height?g.picture.width:g.picture.height;
            /* At least half of the choice, or half of the widest one a panorama has room for. */
            assert(2*narrow+4>=(nominal<shorter/4?nominal:shorter/4));
            assert(narrow>before);
            before=narrow;
        }
    }
    struct FM_crop_composition s={1,1,100,100,30};
    struct FM_crop_layout g;
    assert(FM_crop_compose(6240,4160,a,&s,&g));
    rect(g.window,1088,48,4064,4064); rect(g.photo,1208,168,3824,3824);
    s=(struct FM_crop_composition){17,6,100,100,100};
    assert(FM_crop_compose(6240,4160,a,&s,&g));
    assert(g.picture.width==6240 && g.picture.height==2200 && g.window.height==2200);
}
static void invalid(void)
{
    struct FM_crop_alignment a={64,8};
    const struct FM_crop_composition cases[]={
        {1,0,100,100,0},{0,1,100,100,0},{65536,1,100,100,0},
        {0,0,0,100,0},{0,0,99,100,0},{0,0,UINT_MAX,100,0},
        {0,0,100,99,0},{0,0,100,UINT_MAX,0},{0,0,100,100,250},
        {1,65535,100,100,0},{65535,1,100,100,0},
    };
    struct FM_crop_composition s={0,0,100,100,0};
    struct FM_crop_layout g, before;
    memset(&g,0xa5,sizeof g); before=g;
    for (unsigned int n=0;n<sizeof cases/sizeof cases[0];++n) {
        assert(!FM_crop_compose(7728,5152,a,&cases[n],&g));
        assert(!memcmp(&g,&before,sizeof g));
    }
    assert(!FM_crop_compose(0,5152,a,&s,&g));
    assert(!FM_crop_compose(UINT_MAX,5152,a,&s,&g));
    assert(!FM_crop_compose(7728,16385,a,&s,&g));
    assert(!FM_crop_compose(7728,5152,a,0,&g));
    assert(!FM_crop_compose(7728,5152,a,&s,0));
    assert(!FM_crop_compose(7728,5152,(struct FM_crop_alignment){3,8},&s,&g));
    assert(!FM_crop_compose(7728,5152,(struct FM_crop_alignment){64,0},&s,&g));
    s.digital_crop=200;
    assert(!FM_crop_compose(2,2,a,&s,&g));
    s.digital_crop=100; s.desqueeze=200;
    assert(!FM_crop_compose(2,2,a,&s,&g));
    assert(!memcmp(&g,&before,sizeof g));
    /* Maximum dimensions, ratios and factors must stay bounded. */
    s=(struct FM_crop_composition){65535,65535,100,10000,0};
    assert(FM_crop_compose(16384,16384,a,&s,&g));
    assert(g.output_height==168);
}
static void preview(void)
{
    const struct FM_crop_rect thumb = {0, 6, 160, 108}, large = {0, 24, 640, 432};
    struct FM_crop_rect result = {0};
    struct FM_crop_layout g;
    struct FM_crop_alignment a = {64, 8};
    struct FM_crop_composition s = {65, 24, 100, 100, 0};
    assert(FM_crop_compose(7728, 5152, a, &s, &g));
    assert(FM_crop_preview(7728, 5152, g.window, thumb, &result));
    rect(result, 0, 30, 160, 59);
    assert(FM_crop_preview(7728, 5152, g.window, large, &result));
    rect(result, 0, 120, 640, 239);
    s = (struct FM_crop_composition){17, 6, 125, 100, 0};
    assert(FM_crop_compose(7728, 5152, a, &s, &g));
    assert(FM_crop_preview(7728, 5152, g.window, thumb, &result));
    rect(result, 14, 37, 130, 45);
    assert(FM_crop_preview(7728, 5152, g.window, large, &result));
    rect(result, 62, 148, 514, 183);
    s = (struct FM_crop_composition){0, 0, 100, 100, 30};
    assert(FM_crop_compose(7728, 5152, a, &s, &g));
    assert(FM_crop_preview(7728, 5152, g.window, large, &result));
    rect(result, 10, 24, 618, 432);
    assert(!FM_crop_preview(0, 5152, g.window, thumb, &result));
    assert(!FM_crop_preview(7728, 5152, (struct FM_crop_rect){0,0,2,2}, thumb, &result));
    assert(!FM_crop_preview(7728, 5152, g.window, (struct FM_crop_rect){1,0,160,108}, &result));
    g.window.left = UINT_MAX;
    assert(!FM_crop_preview(7728, 5152, g.window, thumb, &result));
    rect(result, 10, 24, 618, 432);
}

int main(void) { aspect_alignment(); geometry(); every_matte_shape(); preview(); invalid(); return 0; }
