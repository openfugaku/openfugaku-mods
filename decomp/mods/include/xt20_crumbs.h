#ifndef XT20_CRUMBS_H
#define XT20_CRUMBS_H
/* Diagnostic (camera freezes, 2026-11-25): enter/exit counters at Focal's entry points on
 * the X-T20, read over ff80 while the camera runs. A site entered and not left at the last
 * read was running when the camera stopped. Defined by focalized-ui (xt20_flight.c); a weak
 * reference elsewhere, so other bodies' builds count nothing. Sites 5 to 8, the Focal
 * host's renderer, count nothing any more: a declared library has no weak names. */
enum { XT20_CRUMB_SITES = 24, XT20_CRUMB_RING = 32 };
struct Focalized_XT20Crumbs {
    unsigned int magic, seq;
    unsigned int enter[XT20_CRUMB_SITES], leave[XT20_CRUMB_SITES];
    unsigned int ring[XT20_CRUMB_RING]; /* seq << 8 | site << 1 | left */
};
extern volatile struct Focalized_XT20Crumbs Focalized_xt20Crumbs __attribute__((weak));
static inline void xt20_crumb(unsigned int site, unsigned int left)
{
#if defined(__APPLE__) || defined(__EMSCRIPTEN__)
    /* Host and browser builds have no camera flight recorder. */
    (void)site;
    (void)left;
#else
    volatile struct Focalized_XT20Crumbs *c = &Focalized_xt20Crumbs;
    unsigned int n;
    if (!c) return;
    n = __sync_fetch_and_add(&c->seq, 1u);
    if (left) ++c->leave[site]; else ++c->enter[site];
    c->ring[n & (XT20_CRUMB_RING - 1u)] = (n << 8) | (site << 1) | left;
#endif
}
#endif
