#ifndef FOCAL_LIVE_SLIDER_H
#define FOCAL_LIVE_SLIDER_H

#include "focal_list_page.h"
#include "focal_footer.h"
#include "clay.h"
#include <stdint.h>

struct Focal_Theme;
struct Focal_UI;
enum Focal_SliderOperation {
    FOCAL_SLIDER_SET, FOCAL_SLIDER_STEP, FOCAL_SLIDER_ACCEPT, FOCAL_SLIDER_CANCEL,
    /* Go on to what the value opens (content `opens`). */
    FOCAL_SLIDER_OPEN,
};
struct Focal_SliderContent {
    struct Focal_Text title, title_icon, value;
    /* Shown in the middle of the page, or empty. */
    struct Focal_Text message;
    struct Focal_FooterHint hints[2];
    unsigned int title_artwork;
    int minimum, maximum, current;
    unsigned char live_image;
    /* The value opens another editor, as a live picker's option does: LEFT
     * and the first hint accept, ACTIVATE, RIGHT and the second hint open. */
    unsigned char opens;
};

/* The slider as a component: its panel in a control (focal_control.h)
 * that takes keys through focus (UP and DOWN step, the dial adds its
 * detents, ACTIVATE accepts, BACK cancels) and taps and vertical drags on
 * the track. Each is a request to its owning feature through `request`; the
 * content holds the level sampled for this frame, and several requests can
 * come before the next: the owner acts on the level it holds then. */
struct Focal_LiveSliderProps {
    uint32_t id;
    const struct Focal_SliderContent *content;
    /* enum Focal_SliderOperation: SET asks for level `amount` and STEP for
     * `amount` levels up (negative: down), neither kept within the range;
     * the others carry 0. */
    void (*request)(void *context, unsigned int operation, int amount);
    void *context;
};
void Focal_LiveSlider(struct Focal_LiveSliderProps props);
#define FOCAL_LIVE_SLIDER(...) Focal_LiveSlider((struct Focal_LiveSliderProps){__VA_ARGS__})

#endif
