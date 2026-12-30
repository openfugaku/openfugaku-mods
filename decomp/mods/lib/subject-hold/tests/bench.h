/* Made-up scenes in which the right subject is known, for comparing versions of the lock: scenes bench SEED
 *
 * Noise as measured on the camera (logs v10, v11, v13): scatter of a square 0.5 to 5 step scales (half under 1.4), 3 % stray
 * readings where nothing is measured, 5 % missed ones where something is, some squares in between, 1.5 % wild readings. What counts
 * as right is the owner's rule: the most central thing in front, then stay. So this says how well the lock follows that rule in
 * scenes as imagined here; recorded scenes (steady, replay) and the camera decide. */
#include <math.h>
struct thing { double x, y, w, h, d, slope, detail; int id; }; /* middle and half size in squares; distance in step scales */
static double fr(void) { return rnd() / 65536.0; }
static double in(double a, double b) { return a + (b - a) * fr(); }
static u32 hash(int a, int b, int c, int d) { u32 h = 2166136261u; const int v[4] = {a, b, c, d}; for (int i = 0; i < 4; i++) { h ^= (u32)v[i]; h *= 16777619u; h ^= h >> 13; } h *= 0x5bd1e995u; return h ^ h >> 15; }
static double hf(int a, int b, int c, int d) { return (hash(a, b, c, d) & 0xffff) / 65536.0; }

enum { B_MIDDLE, B_SMALL, B_EDGE, B_TWO, B_OFF, B_SHAKE, B_NEARER, B_PAN, B_BRIEF, B_BLOCK, B_FAINT, B_THIN, B_SWAY, B_ALONG, B_RETURN, B_SCRATCHED, B_PIECE, B_POSTS, B_PLAIN, B_GAP, B_TABLE, B_THROUGH, B_BACK, B_KINDS };
static const char *const bench_name[B_KINDS] = {"thing in the middle, clutter behind", "small thing on a plain table", "nearer thing at the edge", "two at one distance",
    "subject off center, wall in the middle", "shaky hands", "subject comes nearer", "camera turns to something else", "blocked for 1 to 3 records", "blocked for good",
    "subject with little detail", "thin subject", "camera pans, subject stays in the box", "camera follows a moving subject", "subject leaves the box and comes back", "small thing on a scratched table", "flat thing, half a square high", "two posts at one distance, panning", "plain cup, only its edges measure", "gap of plain sky between two bars", "thing at the far end of a table", "building through a gap in branches", "back to a tree, lens on the building"};

/* The turning camera as the gyro has it: `v` squares per second across and down. */
static int bench_gyro = 1;
static void feel(double vx, double vy, double off_x, double off_y)
{
    const double per = 1000. / (.0021 / 17 * 25. * 1000); /* 25 mm, squares one half cell apart: counts for one square per second */
    fake_io[7] = bench_gyro ? 2 : 0; ready[0] = ready[1] = ready[2] = 1;
    focal = 2500;
    const double c[2] = {vy * per + off_y + in(-80, 80), vx * per + off_x + in(-80, 80)};
    for (int a = 0; a < 2; a++) fake_io[a] = (u32)(0x8000 + (int)fmax(-32000, fmin(32000, c[a])));
}

static int bench_close;                /* 1: the squares are drawn together around the lock, where the grid has enough of them */
static double sq_x(int a, u32 place) { const double r = place ? test_close[0] : 1; return nc / 2. + (a % nc - nc / 2 + (place ? (int)(place & 15u) - 8 : 0)) * r; } /* middle, in spread squares */
static double sq_y(int a, u32 place) { const double r = place ? test_close[1] : 1; const int rows = n / nc; return rows / 2. + (a / nc - rows / 2 + (place ? (int)(place >> 4 & 15u) - 8 : 0)) * r; }

static int bench(u32 from)
{
    double lit_all = 0, kind_n = 0, kind_on = 0, kind_rec = 0, lit_on = 0, lit_n = 0; int close_n = 0, rec_n = 0, flips = 0;
    static const int sizes[5][2] = {{5, 5}, {7, 7}, {9, 9}, {11, 9}, {13, 9}}, scales[3] = {5, 12, 25};
    double sum_start = 0, sum_hold = 0;
    printf("%-40s %8s %8s %8s\n", "", "start %", "stays %", "worst %");
    for (int kind = 0; kind < B_KINDS; kind++) {
        kind_n = kind_on = kind_rec = 0; int right0 = 0, held = 0, all = 0, runs = 0, bad_runs = 0;
        for (int run = 0; run < 240; run++) {
            seed = from + 7919u * (u32)(run + 1000 * kind); rnd();
            const int z = run % 5, id = (int)(from + (u32)run * 131u + (u32)kind * 100003u); nc = sizes[z][0]; n = nc * sizes[z][1]; step4 = scales[run / 5 % 3]; lock = getenv("VERY") ? 2 : 1; test_place = 0;
            test_reach = bench_close && nc >= 9 ? (int)((nc / 2 + .38 - (nc / 2 + .5) * test_close[0]) / test_close[0]) | (int)((n / nc / 2 + .3 - (n / nc / 2 + .5) * test_close[1]) / test_close[1]) << 4 : 0;
            const double W = nc, H = n / nc, base = in(20, 60);
            struct thing t[10] = {{0}}; int m = 0, block = -1, next = -1; const int records = kind == B_PAN || kind == B_RETURN ? 60 : 40;
            double table = 0, edge_y = 0, wall = base, wall_slope = 0, wall_detail = .7, turn = 0, shake = kind == B_SHAKE ? .5 : .06, nearer = 0;
            /* the subject is t[0] */
            t[m++] = (struct thing){W / 2 + in(-.1, .1) * W, H / 2 + in(-.1, .1) * H, in(.14, .28) * W, in(.16, .34) * H, base + in(25, 70), 0, .85, 0};
            if (t[0].w < .8) t[0].w = .8;
            if (t[0].h < .8) t[0].h = .8;
            const int clutter = kind == B_SMALL || kind == B_SCRATCHED || kind == B_PIECE ? 0 : 3;
            for (int i = 0; i < clutter; i++) t[m] = (struct thing){in(0, W), in(0, .45) * H, in(.08, .2) * W, in(.08, .2) * H, base + in(5, .7 * (t[0].d - base)), 0, .8, m}, m++;
            if (kind == B_SMALL || kind == B_SCRATCHED || kind == B_PIECE) {
                const double sl = in(1.2, 2.8); wall_slope = sl; wall_detail = kind == B_SCRATCHED ? .7 : kind == B_PIECE ? (run % 2 ? .7 : .1) : .03; /* a table seen from above */
                t[0].w = in(.5, .9); t[0].h = in(.5, .9); t[0].d = base + sl * t[0].y + (kind == B_SCRATCHED ? in(6, 10) : in(0, 3)); t[0].detail = 1;
                if (kind == B_PIECE) t[0].w = in(.6, 1.5), t[0].h = in(.22, .4), t[0].d = base + sl * t[0].y + in(8, 20);
                for (int i = 0; i < 3; i++) { t[m] = (struct thing){(i + .5) * W / 3 + in(-.1, .1) * W, .13 * H, W / 6, .13 * H + in(0, .08) * H, 0, 0, .85, m}; t[m].d = base + sl * t[m].y + in(0, 5); m++; }
                t[m] = (struct thing){W / 2, H, W, 1.01, base + sl * H, 0, .85, m}; m++;
            }
            if (kind == B_EDGE) t[m] = (struct thing){fr() < .5 ? in(0, .05) * W : in(.95, 1) * W, in(.2, .8) * H, .11 * W + .2, in(.2, .5) * H, t[0].d + in(15, 60), 0, .85, m}, m++;
            if (kind == B_TWO) { const int side = fr() < .5 ? -1 : 1; t[0].x = W / 2 - side * in(0, .08) * W; t[0].w = .13 * W + .3; t[m] = (struct thing){W / 2 + side * in(.36, .44) * W, H / 2, .1 * W, .25 * H, t[0].d + in(-1, 1), 0, .9, m}; m++; }
            if (kind == B_OFF) t[0].x = W / 2 + (fr() < .5 ? -1 : 1) * in(.2, .27) * W, t[0].w = .15 * W;
            if (kind == B_NEARER) nearer = in(.5, 2.5);
            if (kind == B_BRIEF || kind == B_BLOCK) { block = m; t[m] = (struct thing){-100, H / 2, .4 * W, H, t[0].d + in(30, 60), 0, .9, m}; m++; }
            if (kind == B_FAINT) t[0].detail = .4;
            if (kind == B_THIN) t[0].w = .55, t[0].h = .5 * H, t[0].detail = .9;
            if (kind == B_PAN) { turn = (fr() < .5 ? -1 : 1) * in(.25, .8); next = m; t[m] = t[0]; t[m].id = m; t[m].x += (turn > 0 ? 1 : -1) * in(.95, 1.2) * W; t[m].d = base + in(25, 70); m++; }
            if (kind == B_POSTS) { m = 1; t[0].x = W / 2; t[0].y = H / 2; t[0].w = in(.4, .6); t[0].h = H; t[0].detail = .95; for (int i = -2; i <= 2; i++) if (i) { t[m] = t[0]; t[m].id = m; t[m].x += i * (.27 * W + in(0, .5)); m++; } }
            if (kind == B_PLAIN) { m = 1; t[0].x = W / 2 + in(-.1, .1) * W; t[0].w = in(1, 2.6); t[0].h = in(.3, .6) * H; t[0].detail = 0; shake = .15; }
            if (kind == B_GAP) { m = 2; const double gap = in(1, 2.5), bar = in(.5, 1.6); t[0].y = H / 2; t[0].h = H; t[0].w = bar; t[0].detail = .95; t[0].x = W / 2 - gap - bar; t[1] = t[0]; t[1].x = W / 2 + gap + bar; shake = .15; }
            if (kind == B_TABLE) { m = 1; table = in(1.5, 3.5); shake = .06; edge_y = H / 2 + in(.3, .16 * H); t[0].x = W / 2 + in(-.06, .06) * W; t[0].w = in(.09, .16) * W; t[0].h = in(.14, .22) * H; t[0].y = edge_y - t[0].h + .4; t[0].d = base + in(1.5, 5); wall_detail = .6; }
            if (kind == B_THROUGH) { m = 1; shake = .06; t[0].x = W / 2; t[0].y = H / 2; t[0].w = W; t[0].h = H; t[0].d = base; t[0].detail = .75; const double g = in(.16, .24) * W; for (int i = 0; i < 4; i++) { t[m] = (struct thing){W / 2 + (i & 1 ? 1 : -1) * (g + in(.6, 1.2) + (i > 1 ? in(.5, .15 * W) : 0)), i > 1 ? in(.1, .9) * H : H / 2, in(.5, .9), i > 1 ? in(.2, .4) * H : H, base + 40 + in(-1.5, 1.5), 0, .9, m}; m++; } }
            if (kind == B_BACK) { m = 1; shake = .06; wall_detail = .9; t[0].x = W / 2 + in(-.05, .05) * W; t[0].y = H / 2; t[0].w = in(.09, .16) * W; t[0].h = H; t[0].d = base + in(60, 130); t[0].detail = .9; }
            if (kind == B_SWAY) { t[0].w = .1 * W + .3; t[0].x = W / 2; for (int i = 1; i <= 6; i++) { t[m] = (struct thing){t[0].x + (i % 2 ? 1 : -1) * ((i + 1) / 2) * in(.36, .46) * W, H / 2 + in(-.2, .2) * H, .09 * W, .2 * H, t[0].d + in(-1.5, 1.5), 0, .9, m}; m++; } }
            if (kind == B_ALONG) for (int i = 0; i < 4 && m < 10; i++) t[m] = (struct thing){W / 2 + in(-2, 2) * W, in(.1, .9) * H, in(.08, .3) * W, in(.1, .4) * H, base + in(0, .6) * (t[0].d - base), 0, .9, m}, m++;
            if (kind == B_RETURN) t[0].x = W / 2, t[0].w = .14 * W, t[m] = (struct thing){W / 2 + in(.38, .5) * W, H / 2 + in(-.1, .1) * H, .12 * W, .22 * H, t[0].d + (fr() < .5 ? -1 : 1) * in(9, 20), 0, .85, m}, m++;
            const int t0 = 12 + (int)(rnd() % 8), brief = 1 + (int)(rnd() % 3);
            double cx = 0, cy = 0, tx = 0, ty = 0, vx = 0, vy = 0; const double off_x = in(-200, 200), off_y = in(-200, 200), sway = in(.35, .6) * (W / 2), period = in(1.2, 3), phase = fr() < .5 ? 0 : M_PI; int arrived = -1; double lens = kind == B_BACK ? base : t[0].d + (fr() < .5 ? -1 : 1) * in(20, 100);
            double at_ms = 0, sway_from = 0, ret_from = 0; const double ret_out = (.5 + in(.05, .3)) * W, ret_v = in(5, 14) * W / 11, ret_stay = in(0, .35), ret_back = ret_out - in(.22, .32) * W; const double along = (fr() < .5 ? -1 : 1) * in(1, 12) * W / 11, x0 = t[0].x, y0 = t[0].y; press(); hold.g.zero[0] = hold.g.zero[1] = 0; for (int i = 0; i < 40 && bench_gyro; i++) { feel(in(-.3, .3), in(-.3, .3), off_x, off_y); const s32 rest[2] = {(s32)fake_io[0] - 0x8000, (s32)fake_io[1] - 0x8000}; FM_SubjectHold_rest(&hold, rest); } int ok_start = 0, ok = 0, cnt = 0;
            for (int k2 = 0; k2 < records; k2++) {
                const int dt = 60 + (int)(rnd() % 40); at_ms += dt;
                const double was_x = vx, was_y = vy;
                vx = 10 * (in(-shake, shake) - .1 * (kind == B_PAN || kind == B_SWAY || kind == B_POSTS || kind == B_ALONG || kind == B_RETURN ? 0 : tx)); vy = 10 * (in(-shake, shake) - .1 * ty);
                if (kind == B_PAN && k2 >= t0 && arrived < 0) { vx += 12 * turn; if (fabs(tx) >= fabs(t[next].x - t[0].x)) arrived = k2; }
                if ((kind == B_SWAY || kind == B_POSTS) && k2 > 6) vx += sway * 2 * M_PI / period * cos((at_ms - sway_from) / 1000. * 2 * M_PI / period + phase);
                if ((kind == B_SWAY || kind == B_POSTS) && k2 <= 6) sway_from = at_ms;
                if (kind == B_RETURN && k2 >= t0) { /* out by 5 to 30 % of the box, there for a moment, and back half way: another thing is nearer the middle then */
                    const double t1 = (at_ms - ret_from) / 1000., go = ret_out / ret_v;
                    if (t1 < go) vx += ret_v; else if (t1 >= go + ret_stay && t1 < go + ret_stay + ret_back / ret_v) vx -= ret_v;
                } else if (kind == B_RETURN) ret_from = at_ms;
                if (kind == B_ALONG && k2 >= t0) vx += along * (k2 < t0 + 5 ? (k2 - t0 + 1) / 5. : 1);
                if (k2) { tx += (was_x + vx) / 2 * dt / 1000; ty += (was_y + vy) / 2 * dt / 1000; }
                cx = tx - .05 * vx; cy = ty - .05 * vy; /* the record's picture is 50 ms old */
                feel(vx, vy, off_x, off_y);
                if (kind == B_ALONG) t[0].x = x0 + cx, t[0].y = y0 + cy;
                if (k2) t[0].d += nearer;
                if (block >= 0) t[block].x = k2 >= t0 && (kind == B_BLOCK || k2 < t0 + brief) ? W / 2 + cx : -100;
                for (int a = 0; a < 118; a++) good[a] = 0, depth[a] = 0;
                for (int a = 0; a < n; a++) { /* 8 strips from top to bottom over 1.6 squares, 6 readings each; the square has what most of them say */
                    const double rx = test_place ? test_close[0] : 1, ry = test_place ? test_close[1] : 1, x = sq_x(a, test_place) + cx + rx * in(-.2, .2), y0s = sq_y(a, test_place) + cy + ry * in(-.1, .1), sq = hf(id + 2, a, 0, 0), all_off = (fr() + fr() + fr() + fr() - 2) / .58;
                    int cnt2 = 0; double val[48]; const int odd = fr() < .015, stray = fr() < .03;
                    double s = sq < .5 ? .6 + 1.6 * sq : sq < .9 ? 1.4 + 2.5 * (sq - .5) : 2.4 + 20 * (sq - .9);
                    const double wild = in(base - 20, base + 120);
                    for (int p2 = 0; p2 < 8; p2++) {
                        const double y = y0s + ry * (p2 - 3.5) / 5; int hit = -1; double d = wall + wall_slope * y; if (kind == B_TABLE && y - cy > edge_y) d = base + 1 + table * (y - cy - edge_y);
                        for (int i = 0; i < m; i++) if (fabs(x - t[i].x) <= t[i].w && fabs(y - t[i].y) <= t[i].h && (hit < 0 || t[i].d > t[hit].d)) hit = i;
                        if (hit >= 0) d = t[hit].d;
                        const int lx = (int)floor(hit < 0 ? x : x - t[hit].x + 50), ly = (int)floor(hit < 0 ? y : y - t[hit].y + 50);
                        double edge = 0; /* a plain thing: any square that touches its side reads the edge */
                        if (kind == B_PLAIN) { const double hw = (test_place ? test_close[0] : .77) / 2; if (fabs(y - t[0].y) <= t[0].h && (fabs(x - t[0].x + t[0].w) < hw || fabs(x - t[0].x - t[0].w) < hw)) edge = .8, d = t[0].d; }
                        const int sky = kind == B_GAP && hit < 0 && x > t[0].x && x < t[1].x;
                        const int dull = (kind == B_SCRATCHED || kind == B_PIECE) && hit < 0; const double own = hf(id + 3, hit, lx, ly);
                        double share = hf(id, hit, lx, ly) < (hit < 0 ? wall_detail : t[hit].detail) ? (dull ? .15 + .35 * own : .4 + .6 * own) : .04;
                        const int gone_soft = kind == B_BACK && hit == 0 && lens < t[0].d - 45; /* far too blurred */
                        if (gone_soft) share = hf(id + 7, k2, a, 0) < .3 ? .5 : .02, d = base + (t[0].d - base) * (.6 + .6 * hf(id + 8, k2, a, 0));
                        if (edge > 0) share = edge;
                        if (sky) share = .04;
                        double blur = fabs(d - lens) / 60; blur = 1 + (blur > 1.5 ? 1.5 : blur);
                        for (int sl = 0; sl < 6; sl++) {
                            s16 *const x2 = &reading[a][p2][sl]; *x2 = LOST;
                            if (!(stray || odd) && fr() >= share) continue;
                            const double e = (fr() + fr() + fr() + fr() - 2) / .58, v2 = stray || odd ? wild + 2 * e : share < .1 ? in(base - 20, base + 120) : d + s * blur * (.7 * all_off + .8 * e);
                            *x2 = (s16)lrint(step4 * v2); val[cnt2++] = v2;
                        }
                    }
                    for (int i = 1; i < cnt2; i++) for (int i2 = i; i2 && val[i2] < val[i2 - 1]; i2--) { const double v3 = val[i2]; val[i2] = val[i2 - 1]; val[i2 - 1] = v3; }
                    int top0 = 0, top_n = 0; for (int i = 0, from2 = 0; i < cnt2; i++) { if (i && val[i] - val[i - 1] > 1.4) from2 = i; if (i - from2 + 1 > top_n) top_n = i - from2 + 1, top0 = from2; }
                    strong_by[a] = (u8)top_n;
                    if (top_n < 5) continue;
                    good[a] = 1; depth[a] = (s16)lrint(step4 * val[top0 + top_n / 2]);
                }
                for (int a = 0; a < n; a++) sampled[a] = depth[a];
                const u32 at_place = test_place; int area; do area = (int)(rnd() % (u32)n); while (!good[area] && rnd() % 200);
                const double got = 1.0 * frame(area, (int)(lens * step4), dt) / step4; lens = got;
                const struct thing *want = &t[0]; int judge = k2 >= 7;
                if (kind == B_PAN) { if (k2 >= t0) judge = arrived >= 0 && k2 >= arrived + 10; if (arrived >= 0) want = &t[next]; }
                if (kind == B_RETURN && k2 >= t0) judge = (at_ms - ret_from) / 1000. > (ret_out + ret_back) / ret_v + ret_stay + .15;
                if (kind == B_BLOCK) { if (k2 >= t0) judge = k2 >= t0 + 10; if (k2 >= t0) want = &t[block]; }
                int fine = fabs(got - want->d) <= 5 + nearer; if (kind == B_TABLE) fine = fine && fabs(sq_x((int)hold.k.square, at_place) + cx - want->x) <= want->w + .6 && fabs(sq_y((int)hold.k.square, at_place) + cy - want->y) <= want->h + .6;
                if (kind == B_TWO || kind == B_SWAY || kind == B_POSTS) fine = fine && fabs(sq_x((int)hold.k.square, at_place) + cx - want->x) <= (kind == B_POSTS ? 1.1 : want->w + 1.5);
                if (k2 == 6) ok_start = fabs(got - t[0].d) <= 5 + nearer && (kind != B_TABLE || fine) && (kind != B_TWO || fabs(sq_x((int)hold.k.square, at_place) + cx - t[0].x) <= t[0].w + 1.5);
                if (judge) { cnt++; ok += fine; }
                rec_n++; close_n += at_place != 0; flips += !at_place != !test_place;
                if (judge && fine && !hold.k.picks && nc >= 9) { /* the squares lit: how many, and how many of them on the subject */
                    if (kind < B_PLAIN) lit_n++;
                    kind_rec++;
                    for (int o = 0; o < (int)(GROUP * GROUP); o++) if (hold.shown[o] || (o == (int)(GROUP * GROUP) / 2 && !hold.own_off)) {
                        const int qx = (int)hold.k.square % nc + o % (int)GROUP - REACH_LIT, qy = (int)hold.k.square / nc + o / (int)GROUP - REACH_LIT;
                        if (qx < 0 || qy < 0 || qx >= nc || qy >= n / nc) continue;
                        const int q2 = qy * nc + qx; const double px = sq_x(q2, at_place) + cx, py = sq_y(q2, at_place) + cy, rx = at_place ? test_close[0] : .77, ry = at_place ? test_close[1] : .62;
                        const int center = kind == B_GAP ? fabs(px - t[0].x) <= t[0].w + rx / 2 || fabs(px - t[1].x) <= t[1].w + rx / 2 : fabs(px - want->x) <= want->w && fabs(py - want->y) <= want->h + ry / 2;
                        kind_n++; kind_on += center;
                        if (kind < B_PLAIN) lit_all++, lit_on += fabs(px - want->x) <= want->w + rx / 2 && fabs(py - want->y) <= want->h + ry / 2;
                    }
                }
            }
            runs++; right0 += ok_start; held += ok; all += cnt; bad_runs += cnt && 2 * ok < cnt;
        }
        printf("%-40s %8.1f %8.1f %8.1f\n", bench_name[kind], 100.0 * right0 / runs, 100.0 * held / all, 100.0 * bad_runs / runs);
        if (kind >= B_PLAIN) { printf("    lit %.1f squares, %.1f %% of them with their middle on it\n", kind_n / kind_rec, 100 * kind_on / kind_n); continue; }
        sum_start += 100.0 * right0 / runs; sum_hold += 100.0 * held / all;
    }
    printf("lit (9x9 and more): %.1f squares, %.1f %% on the subject; drawn together in %.0f %% of all records, %.1f changes per 100\n", lit_all / lit_n, 100 * lit_on / lit_all, 100. * close_n / rec_n, 100. * flips / rec_n);
    printf("%-40s %8.1f %8.1f\n", "all", sum_start / B_PLAIN, sum_hold / B_PLAIN);
    return 0;
}
