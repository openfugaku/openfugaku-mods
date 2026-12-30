#ifndef FOCAL_LIVE_PICKER_H
#define FOCAL_LIVE_PICKER_H

#include <stdint.h>

#include "focal_footer.h"
#include "focal_lazy_list.h"
#include "focal_list_page.h"

/* A film's box as the ground of an option's name: a stripe on top, the name on the body, bands below. Colors are
 * 0xffRRGGBB, 0 for a part the box lacks; lengths are pixels of a 720x480 screen. */
struct Focal_PickerBox {
    unsigned int corner, slant;  /* the stripe's left end: a square, or cut slantwise with a line of `slant` */
    /* The stripe has the first color up to that place, then each next one at its own, blended in between. */
    struct { unsigned int at, color; } stripe[3];
    unsigned int body, side;     /* `side`: a block at the body's left end */
    struct { unsigned int height, color; } base[3];
    unsigned char light_text;
};

/* One live-view picker option, read by the component's data source. */
struct Focal_PickerOption {
    struct Focal_Text name, description;
    unsigned int artwork;
    unsigned int artwork_width, artwork_height;
    /* The stock place's paint set for stock vector artwork, 0 when the ID
     * supplies its own colors. */
    unsigned int paint_set;
    /* Fit the wheel's symbol cell. Badges keep their own aspect ratio. */
    unsigned char symbol;
    unsigned char opens, text_chip, fit_text_chip, text_preview;
    const struct Focal_PickerBox *box; /* the card's name stands on this box, or null for the plain ground */
};

struct Focal_LivePickerSource {
    void (*option)(const void *context, uint32_t index,
                   struct Focal_PickerOption *out);
    /* Wheel rows use artwork or a text chip. The full option supplies card text. */
    void (*visual)(const void *context, uint32_t index,
                   struct Focal_PickerOption *out);
    uint32_t (*key)(const void *context, uint32_t index);
    int (*allowed)(const void *context, uint32_t index);
};

struct Focal_LivePickerDelegate {
    void (*focused)(void *context, unsigned int index);
    void (*selected)(void *context, unsigned int index);
    void (*rows)(void *context, const struct Focal_LazyRows *rows);
    void (*hint_selected)(void *context, unsigned int index);
    void (*opened)(void *context, unsigned int index);
    void (*back)(void *context);
    int (*input)(void *context, unsigned int index, const struct Focal_Event *event);
};

/* Horizontal choices for the focused item in a live-view icon rail. */
struct Focal_RailChoices {
    const char *title;
    struct {
        unsigned int artwork;
        const char *label;
    } items[6];
    unsigned int count, selected;
};

struct Focal_LivePickerProps {
    uint32_t id;                    /* the caller's name for this picker, or 0 */
    const struct Focal_LivePickerSource *source;
    const struct Focal_LivePickerDelegate *delegate;
    void *context;
    unsigned int count;
    int current;                    /* option to check, or -1 for the focus marker alone */
    struct Focal_FocusRequest focus;
    struct Focal_Text title, name, description;
    const struct Focal_FooterHint *hints;
    unsigned int hint_count;
    /* A rail keeps the icons on the left and expands the focused row
     * across the live image. Null uses the centered wheel. */
    const struct Focal_RailChoices *rail;
    unsigned char opens, accent;
    unsigned char contrast_checkmark;
    /* A sunken strip, as a dial's: a pan chooses once its momentum ends. */
    unsigned char recessed;
    unsigned char text_preview;     /* draw the selected name over the live preview */
    /* The X Processor 4 bodies' own wheel: white marks at the options and none past the ends, a taller one
     * at the option it opened on, a white tile at the focus, no checkmark and no lane for one. */
    unsigned char marks;
    int opened_on;                  /* with `marks`: that option, or -1 */
    const struct Focal_PickerBox *box; /* of the focused option */
};

/* Fixed well behind the moving choices, using the camera's picker palette. */
Clay_ElementDeclaration Focal_PickerWell(float width, float height, int recessed);

void Focal_LivePicker(struct Focal_LivePickerProps props);
#define FOCAL_LIVE_PICKER(...) Focal_LivePicker((struct Focal_LivePickerProps){__VA_ARGS__})

/* Queries are addressed by the caller's picker id. */
uint32_t Focal_LivePicker_listID(uint32_t picker);
unsigned int Focal_LivePicker_focused(uint32_t picker);
int Focal_LivePicker_rows(uint32_t picker, struct Focal_LazyRows *out);
void Focal_LivePicker_scrollMetrics(uint32_t picker,
                                     struct Focal_ScrollMetrics *out);
int Focal_LivePicker_scrollTo(uint32_t picker, float offset, int immediate,
                               uint32_t now_ms);

#endif
