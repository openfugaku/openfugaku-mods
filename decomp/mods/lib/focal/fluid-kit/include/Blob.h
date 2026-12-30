#ifndef FOCAL_FLUID_BLOB_H
#define FOCAL_FLUID_BLOB_H

/* Rounded rectangles melted together, solved exactly (MIT, Copyright (c) 2026
 * Mikhail Mogilnikov): ported from Fluid Kit's blur/blob.ts. Pure geometry,
 * no Clay and no allocator: shapes in, an outline of points and edges out.
 *
 * Two shapes closer than twice the fillet radius gain a neck, as if a ball of
 * that radius rolled around them; the neck is concave, thins as they part and
 * snaps at twice the radius. The outline is the union's actual boundary:
 * shape sides cut where they meet another shape or a fillet, joined with the
 * fillet arcs, so overlapping pieces leave no seams.
 *
 * The working set is the caller's struct: eight shapes, 96 outline points, 96
 * edges, 16 necks and 16 melts. A build that does not fit returns a nonzero
 * status and leaves the blob empty. */

#define FOCAL_FLUID_BLOB_SHAPES 8u
#define FOCAL_FLUID_BLOB_POINTS 96u
#define FOCAL_FLUID_BLOB_EDGES 96u
#define FOCAL_FLUID_BLOB_NECKS 16u
#define FOCAL_FLUID_BLOB_NECK_POINTS 8u
#define FOCAL_FLUID_BLOB_LOOPS 8u

struct Focal_FluidPoint {
    float x, y;
};

/* A rounded rectangle: the signed-distance box, with a single radius. */
struct Focal_FluidBox {
    float x, y, width, height, radius;
};

/* An input shape. The builder copies it. */
struct Focal_FluidShape {
    float x, y, width, height, radius;
};

/* One outline edge: a straight segment, or an arc no wider than a half turn.
 * Its orientation follows the outline clockwise on screen (y down), and its
 * outward normal is whatever faces away from the surface. */
struct Focal_FluidEdge {
    unsigned char line; /* 1: a segment; 0: an arc */
    unsigned char turn; /* an arc's sweep sign: 1 clockwise on screen */
    unsigned char out;  /* 1 when the arc bulges out of the surface */
    /* A segment: its start and direction. */
    float x0, y0, ex, ey, len2, nx, ny;
    /* An arc: its center, radius and start and end unit directions. */
    float cx, cy, radius, ux0, uy0, ux1, uy1;
};

/* Where two shapes melt: the fillets' tangent points, and how far along the
 * melt is (0 when the neck appears, 1 once it is at least a radius thick). */
struct Focal_FluidMelt {
    struct Focal_FluidPoint core[3];
    unsigned char core_count;
    float strength;
};

/* One neck, wound clockwise and overlapping its shapes on purpose: inside
 * them its edges stay away from the union's outline. It is a closed polygon,
 * minus the fillet discs along the edges marked as arcs. */
struct Focal_FluidNeck {
    struct Focal_FluidPoint points[FOCAL_FLUID_BLOB_NECK_POINTS];
    float arc_x[FOCAL_FLUID_BLOB_NECK_POINTS];
    float arc_y[FOCAL_FLUID_BLOB_NECK_POINTS];
    float arc_radius[FOCAL_FLUID_BLOB_NECK_POINTS];
    unsigned char arc[FOCAL_FLUID_BLOB_NECK_POINTS];
    unsigned char point_count;
};

/* One closed outline loop: a run of edges, and one start point per edge. */
struct Focal_FluidLoop {
    unsigned short first_point, first_edge;
    unsigned short point_count, edge_count;
};

struct Focal_FluidBlob {
    struct Focal_FluidShape shapes[FOCAL_FLUID_BLOB_SHAPES];
    struct Focal_FluidPoint points[FOCAL_FLUID_BLOB_POINTS];
    struct Focal_FluidEdge edges[FOCAL_FLUID_BLOB_EDGES];
    unsigned short point_count, edge_count;
    unsigned short point_starts[FOCAL_FLUID_BLOB_SHAPES + 1];
    unsigned short edge_starts[FOCAL_FLUID_BLOB_SHAPES + 1];
    unsigned char shape_count, neck_count, melt_count, loop_count;
    unsigned char loop_starts[FOCAL_FLUID_BLOB_SHAPES + 1];
    float x, y, width, height;
    struct Focal_FluidNeck necks[FOCAL_FLUID_BLOB_NECKS];
    struct Focal_FluidMelt melts[FOCAL_FLUID_BLOB_NECKS];
    struct Focal_FluidLoop loops[FOCAL_FLUID_BLOB_LOOPS];
};

struct Focal_FluidNearest {
    float distance, normal_x, normal_y;
    int inside;
};

/* The shape's radius fitted to it: within 0 and half its smaller side. */
float Focal_FluidBlobShapeRadius(const struct Focal_FluidShape *shape);

/* Melt the shapes wherever they are closer than merge. Return 0, or nonzero
 * when the shapes do not fit, leaving the blob empty. */
int Focal_FluidBlobBuild(struct Focal_FluidBlob *blob,
                         const struct Focal_FluidShape *shapes,
                         unsigned int count, float merge);

/* Signed distance to the union, negative inside. Exact on the outline and
 * outside; inside, the depth below the piece that reaches deepest. */
float Focal_FluidBlobDistance(const struct Focal_FluidBlob *blob,
                              float px, float py);

/* Copy the outline's edges, at most capacity. With no buffer, return the
 * count the outline needs. */
unsigned int Focal_FluidBlobEdges(const struct Focal_FluidBlob *blob,
                                  struct Focal_FluidEdge *edges,
                                  unsigned int capacity);

/* The nearest edge: its distance, its outward normal there, and which side
 * the point is on. */
void Focal_FluidBlobNearest(const struct Focal_FluidEdge *edges,
                            unsigned int count, float px, float py,
                            struct Focal_FluidNearest *nearest);

/* The interior between y0 and y1, with the two side coordinates at each
 * end. Trapezoids partition the filled outline without overlapping. */
struct Focal_FluidTrapezoid {
    float left0, right0, left1, right1;
};

typedef int (*Focal_FluidBlobEmit)(void *context, float y0, float y1,
                                  const struct Focal_FluidTrapezoid *parts,
                                  unsigned int count);

/* Flatten the outline with at most tolerance of chord error and sweep the
 * resulting closed loops in increasing y. Each callback gets the shapes
 * in a band ordered from left to right. A nonzero emit result stops the
 * sweep. Returns nonzero if stopped or the contour does not fit. Like build,
 * this runs on the toolkit's layout task with one shared scratch space. */
int Focal_FluidBlobTessellate(const struct Focal_FluidBlob *blob, float tolerance,
                             Focal_FluidBlobEmit emit, void *context);

/* The loops of the outline. */
unsigned int Focal_FluidBlobLoopCount(const struct Focal_FluidBlob *blob);
int Focal_FluidBlobLoopIsClockwise(const struct Focal_FluidBlob *blob,
                                   unsigned int loop);
unsigned int Focal_FluidBlobLoopPointCount(const struct Focal_FluidBlob *blob,
                                           unsigned int loop);
struct Focal_FluidPoint Focal_FluidBlobLoopPoint(const struct Focal_FluidBlob *blob,
                                                 unsigned int loop,
                                                 unsigned int point);

/* Signed distances to a rounded rectangle and to a closed polygon, negative
 * inside. The box uses its radius as given; callers fit it first. A polygon
 * closes from its last point back to its first. */
float Focal_FluidRoundedBox(float px, float py, struct Focal_FluidBox box);
float Focal_FluidPolygon(float px, float py,
                         const struct Focal_FluidPoint *points,
                         unsigned int count);

#endif
