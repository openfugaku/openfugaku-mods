#ifndef X70_COLOR_CHROME_H
#define X70_COLOR_CHROME_H
/* Color Chrome / FX Blue on a packed Y0 Y1 Cb Cr raster: luma of saturated
 * colors drops by an amount set by the X100VI 1.31 firmware's rows and header
 * planes (law.py). On X100VI working codes that is the node law: rows mixed
 * between hue nodes, nothing fitted. On a stock film's sRGB codes it is the
 * fitted sector law. Chroma is never changed. Camera-independent: the caller
 * owns rasters and caches.
 *
 * Per pair, at i = (Cr >> 1) << 7 | Cb >> 1: map[i] = M | M << 8 | e << 16
 * with e = Dc | Db << 8 and M what Y loses before its row function: the node
 * law's amount A, or Y - min(R, G, B) (one of Dc, Db is then 0). Each Y
 * reads gates[x] = Gc | Gb << 16 at x = max(0, Y - M) and becomes
 * max(0, Y - ((Dc * Gc + Db * Gb + 128) >> 8)). Pairs with e == 0 are skipped,
 * or, when every row drops (dense), stored unchanged. */

#define X70_CHROME_TURN (360 * 64)   /* hue unit: 1/64 degree */

struct x70_chrome_shape {
    int codes[4];                    /* three codes, then 0 */
    int primary[4], secondary[4];    /* segment i: secondary[i] + primary[i] * x >> 8 */
};

/* 57 words; law.py Config.words() writes the same layout. */
struct x70_chrome_config {
    unsigned int bounds[6];          /* sector starts or nodes, 1/64 degree, ascending, < X70_CHROME_TURN */
    unsigned int family[6];          /* per sector or node: 0 Color Chrome, 1 FX Blue */
    unsigned int scale[6];           /* per sector or node: Q8 of the family's Weak shape, <= 1024 */
    unsigned int kappa[2];           /* sector law, per family: luma drop per plane unit, Q24, < 1 << 20 */
    int planes[6][2];                /* (Cb, Cr) normals, |n| < 2048: the node law's six, or two per family */
    unsigned int nodes;              /* 1: the node law */
    struct x70_chrome_shape shapes[2];
};

struct x70_chrome_tables {
    unsigned int map[128 * 128];     /* (Cr >> 1) << 7 | Cb >> 1 -> M | M << 8 | Dc << 16 | Db << 24 */
    unsigned int gates[256];         /* Gc | Gb << 16 */
    struct x70_chrome_config config;
    unsigned int ready;
    unsigned int dense;              /* every row drops: few pairs skip, rows run branch-free */
};

/* Builds the tables (about 5.5 M instructions). 0, or -22 for an invalid
 * configuration (tables->ready is then 0). A drop above 8 bits saturates. */
int x70_chrome_prepare(const struct x70_chrome_config *, struct x70_chrome_tables *);

/* `count` rows of `pairs` packed pairs, `stride` bytes apart, word-aligned,
 * in place. Returns 0, or -22. */
int x70_chrome_rows(const struct x70_chrome_tables *, unsigned char *rows,
                    unsigned int pairs, unsigned int count, unsigned int stride);

/* The same on pairs whose bytes lie in another order, named by the offset of
 * each component within a pair. */
struct x70_chrome_order { unsigned char y0, y1, cb, cr; };
int x70_chrome_rows_in_order(const struct x70_chrome_tables *, unsigned char *rows, unsigned int pairs,
                             unsigned int count, unsigned int stride, const struct x70_chrome_order *);

#endif
