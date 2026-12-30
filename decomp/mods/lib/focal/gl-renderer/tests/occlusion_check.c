#include "focal_layer_gl_occlusion.h"
#include "utest.h"
#include <stdio.h>
#include <string.h>

static int *check_result;

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

enum { WIDTH = 64, HEIGHT = 48 };
static struct Focal_LayerGL batch;
static struct Focal_LayerGLOcclusion occlusion;
static unsigned char reference[HEIGHT][WIDTH][4], optimized[HEIGHT][WIDTH][4];

static void reset(void)
{
    memset(&batch, 0, sizeof batch);
    Focal_LayerGL_initStorage(&batch);
    batch.atlas[FOCAL_LAYER_GL_ATLAS + 1] = 255;
}
static void quad(int x, int y, int width, int height,
    unsigned char red, unsigned char alpha, unsigned int texture)
{
    unsigned int i = batch.quads++;
    struct Focal_LayerGLVertex *v = &batch.vertices[i * 4];
    v[0] = (struct Focal_LayerGLVertex){.x=x,.y=y,.u=1,.v=1,.rgba={red,80,120,alpha}};
    v[1]=v[0]; v[1].x += width;
    v[2]=v[1]; v[2].y += height;
    v[3]=v[0]; v[3].y += height;
    batch.spans[batch.span_count++] = (struct Focal_LayerGLSpan){
        .first=i,.count=1,.texture=texture,.clip={0,0,WIDTH,HEIGHT}};
}
static int covers(int left, int top, int right, int bottom)
{
    struct FM_GLDamage damage={.left=left,.top=top,.right=right,.bottom=bottom};
    struct FM_Rect uncovered[FM_GL_DAMAGE_RECTS];
    Focal_LayerGLOcclusion_init(&occlusion, &batch, WIDTH, HEIGHT);
    return !Focal_LayerGL_uncoveredDamage(&occlusion, &batch, WIDTH, HEIGHT, &damage, uncovered);
}
static int covers_viewport(void) { return covers(0,0,WIDTH,HEIGHT); }
static void paint(unsigned char image[HEIGHT][WIDTH][4], unsigned int q,
    const struct FM_Rect *clip)
{
    const struct Focal_LayerGLVertex *v = &batch.vertices[q * 4];
    int left=v[0].x < v[2].x ? v[0].x : v[2].x;
    int right=v[0].x > v[2].x ? v[0].x : v[2].x;
    int top=v[0].y < v[2].y ? v[0].y : v[2].y;
    int bottom=v[0].y > v[2].y ? v[0].y : v[2].y;
    unsigned int alpha=v[0].rgba[3];
    int x,y,c;
    if (left < clip->left) left=clip->left;
    if (top < clip->top) top=clip->top;
    if (right > clip->right) right=clip->right;
    if (bottom > clip->bottom) bottom=clip->bottom;
    for (y=top;y<bottom;++y) for (x=left;x<right;++x) {
        for (c=0;c<3;++c)
            image[y][x][c]=(v[0].rgba[c]*alpha+image[y][x][c]*(255-alpha)+127)/255;
        image[y][x][3]=(alpha*255+image[y][x][3]*(255-alpha)+127)/255;
    }
}
static void compare(void)
{
    unsigned int i,q,p;
    struct FM_Rect visible[FOCAL_LAYER_GL_VISIBLE_RECTS];
    memset(reference,0,sizeof reference);
    memset(optimized,0,sizeof optimized);
    Focal_LayerGLOcclusion_init(&occlusion,&batch,WIDTH,HEIGHT);
    for (i=0;i<batch.span_count;++i) {
        const struct Focal_LayerGLSpan *s=&batch.spans[i];
        struct FM_Rect clip={s->clip[0],s->clip[1],s->clip[2],s->clip[3]};
        unsigned int first=s->first, end=s->first+s->count;
        for(q=first;q<end;++q) paint(reference,q,&clip);
        /* Drawing paints each quad where no later cover hides it. */
        for(q=first;q<end;++q) {
            unsigned int count=Focal_LayerGL_visible(&occlusion,q+1,&clip,visible);
            for(p=0;p<count;++p) paint(optimized,q,&visible[p]);
        }
    }
    if (memcmp(reference,optimized,sizeof reference)) {
        for(int y=0;y<HEIGHT;++y) for(int x=0;x<WIDTH;++x)
            if(memcmp(reference[y][x],optimized[y][x],4)) {
                fprintf(stderr,"Occlusion changed pixel %d,%d\n",x,y);
                CHECK(0);
            }
    }
}
UTEST(layer_gl, occlusion_paint_order)
{
    check_result = utest_result;
    struct FM_Rect bounds={0,0,WIDTH,HEIGHT}, visible[FOCAL_LAYER_GL_VISIBLE_RECTS];
    reset();
    quad(0,0,WIDTH,HEIGHT,10,255,0);
    quad(0,0,WIDTH,HEIGHT,100,255,0);
    compare();
    CHECK(covers_viewport());
    CHECK(!Focal_LayerGL_visible(&occlusion,1,&bounds,visible));
    /* Overlapping, clipped and translucent overlays preserve paint order. */
    quad(4,3,35,32,50,128,0);
    quad(16,10,42,30,220,255,0);
    quad(2,2,60,44,240,255,1);
    batch.spans[4].clip[2]=40;
    quad(52,42,-20,-16,80,255,0);
    batch.spans[5].clip[0]=36;
    compare();
    /* Textures, gradients and transparent tiles cannot hide earlier paint. */
    reset();quad(0,0,WIDTH,HEIGHT,80,255,1);
    CHECK(!covers_viewport());
    batch.spans[0].texture=0;
    batch.vertices[1].rgba[0]=0;
    CHECK(!covers_viewport());
    batch.vertices[1].rgba[0]=80;
    batch.atlas[FOCAL_LAYER_GL_ATLAS+1]=254;
    CHECK(!covers_viewport());
    batch.atlas[FOCAL_LAYER_GL_ATLAS+1]=255;
    batch.spans[0].clip[3]=HEIGHT-1;
    CHECK(!covers_viewport());
    /* A cover inside the current draw range must itself still be drawn. */
    reset();quad(0,0,WIDTH,HEIGHT,10,255,0);quad(0,0,WIDTH,HEIGHT,100,255,0);
    batch.span_count=1;batch.spans[0].count=2;
    compare();
    Focal_LayerGLOcclusion_init(&occlusion,&batch,WIDTH,HEIGHT);
    CHECK(Focal_LayerGL_visible(&occlusion,2,&bounds,visible)==1);
    CHECK(!Focal_LayerGL_visible(&occlusion,1,&bounds,visible));
    /* An opaque layer's box hides earlier paint even when its own content is
     * textured and cannot cover anything itself. */
    reset();quad(0,0,WIDTH,HEIGHT,10,128,0);quad(8,6,40,30,100,255,1);
    batch.covers[0]=(struct Focal_LayerGLCover){.bounds={8,6,48,36},.quad=1};
    batch.cover_count=1;
    compare();
    CHECK(occlusion.count==1);
    CHECK(Focal_LayerGL_visible(&occlusion,1,&bounds,visible)==4);
    CHECK(Focal_LayerGL_visible(&occlusion,2,&bounds,visible)==1);
    /* An opaque rail and shifted page jointly cover the complete target. */
    reset();quad(0,0,8,HEIGHT,10,255,0);quad(8,0,WIDTH-8,HEIGHT,100,255,0);
    CHECK(covers_viewport());
    batch.vertices[4].x += 1; batch.vertices[7].x += 1;
    CHECK(!covers_viewport());
    /* Damage inside an opaque panel is covered though the viewport is not:
     * every rectangle of it, and not past the panel's edge or its clip. */
    reset();quad(0,0,WIDTH,HEIGHT,10,128,0);quad(16,8,40,36,100,255,0);
    CHECK(!covers_viewport());
    CHECK(covers(16,8,56,44));
    CHECK(covers(20,10,50,20));
    CHECK(!covers(15,10,50,20));
    CHECK(!covers(20,10,57,20));
    {
        struct FM_GLDamage damage={.left=20,.top=10,.right=56,.bottom=44,.count=2,
            .rectangles={{20,10,50,20},{30,30,56,44}}};
        struct FM_Rect uncovered[FM_GL_DAMAGE_RECTS];
        Focal_LayerGLOcclusion_init(&occlusion, &batch, WIDTH, HEIGHT);
        CHECK(!Focal_LayerGL_uncoveredDamage(&occlusion, &batch, WIDTH, HEIGHT, &damage, uncovered));
        damage.rectangles[1].bottom=45; damage.bottom=45;
        CHECK(Focal_LayerGL_uncoveredDamage(&occlusion, &batch, WIDTH, HEIGHT, &damage, uncovered) == 1);
        CHECK(uncovered[0].left == 30 && uncovered[0].right == 56);
        CHECK(uncovered[0].top == 44 && uncovered[0].bottom == 45);
    }
    batch.spans[1].clip[2]=40;
    CHECK(!covers(20,10,50,20));
    CHECK(covers(20,10,40,20));
    /* Fragment and cover capacities fall back to conservative overdraw. */
    reset();quad(0,0,WIDTH,HEIGHT,10,255,0);
    for(unsigned int i=0;i<80;++i) quad(2+(i%10)*6,2+(i/10)*5,2,2,240,255,0);
    compare();
    CHECK(occlusion.count==1); /* Small covers retain conservative overdraw. */
    CHECK(Focal_LayerGL_visible(&occlusion,1,&bounds,visible)==1);
    for(unsigned int i=0;i<80;++i) quad(0,0,WIDTH,HEIGHT,240,255,0);
    compare();
    CHECK(occlusion.count==FOCAL_LAYER_GL_OCCLUDERS);
}

UTEST_MAIN()
