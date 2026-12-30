#ifndef FOCAL_FLOATING_CHEVRON_H
#define FOCAL_FLOATING_CHEVRON_H

struct Focal_Theme;

enum Focal_ChevronStyle { FOCAL_CHEVRON_TEXT, FOCAL_CHEVRON_LIVE };
enum Focal_ChevronDirection { FOCAL_CHEVRON_BACK, FOCAL_CHEVRON_FORWARD };
/* Both directions sample the same cached glyph and silhouette masks. */
struct Focal_FloatingChevronProps {
    enum Focal_ChevronDirection direction;
    enum Focal_ChevronStyle style;
    int z_index;
};

void Focal_FloatingChevron(struct Focal_FloatingChevronProps props);
#define FOCAL_FLOATING_CHEVRON(...) Focal_FloatingChevron((struct Focal_FloatingChevronProps){__VA_ARGS__})

#endif
