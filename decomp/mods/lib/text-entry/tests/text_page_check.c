/* Feed the stock page's key numbers through a ratio session. The drawing request and the row that
 * asked for text are the only UI boundaries. */
#include <assert.h>
#include <string.h>
#include "x70_menu.h"
#include "xpp_menu_entries.h"
#include "fm_text_entry.h"
#include "fm_text_entry_host.h"
#include "fm_aspect_catalog.h"

static int edits, answers, returns, running;
static image_aspect_ratio_t added;
extern const struct xpp_menu_dynamic *const xpp_menu_dynamic_extra_pages[];
static const struct xpp_menu_dynamic *page;

void x70_menu_redraw(void) {}
unsigned int xpp_menu_dynamic_extra_base(void) { return 3; }
int FM_Projection_answer(int answer)
{
    if (!running) return 0;
    assert(answer == XPP_MENU_DYN_OPEN(3));
    ++answers;
    return 1;
}
void FM_Projection_returnToRow(void) { ++returns; }

static int valid(const char *text)
{
    image_aspect_ratio_t ratio;
    return image_aspect_ratio_parse(text, &ratio) && shape_aspect_ratio_can_edit(IMAGE_ASPECT_RATIO(0, 0), ratio);
}
static void done(const char *text)
{
    if (!image_aspect_ratio_parse(text, &added)) return;
    assert(shape_aspect_ratio_edit(IMAGE_ASPECT_RATIO(0, 0), added));
    ++edits;
}

static int open_session(const char *initial)
{
    return FM_TextEntry_open(&(struct FM_TextEntryRequest){
        .title = initial[0] ? "EDIT RATIO" : "ADD RATIO", .charset = FM_TEXT_ENTRY_CHARSET_RATIO,
        .initial = initial, .maximum = 11, .validate = valid, .done = done,
    });
}
static void open_editor(const char *initial)
{
    running = 1;
    assert(open_session(initial));
    running = 0;
    assert(page->count() == 6 && !strcmp(page->title(), initial[0] ? "EDIT RATIO" : "ADD RATIO"));
    assert(strstr(page->label(2), "[1]"));
}

int main(void)
{
    page = xpp_menu_dynamic_extra_pages[0];
    /* Without a row of stock's menu asking, there is no page to open. */
    assert(!open_session("") && !answers);
    open_editor("");
    assert(!strcmp(page->label(0), "|"));
    /* 1:5, then OK. */
    const unsigned int keys[] = {1, 3, 4, 1, 5, 5, 1, 3, 3, 5};
    for (unsigned int i = 0; i < sizeof keys / sizeof keys[0]; ++i)
        assert(page->activate(0, keys[i]) == XPP_MENU_DYN_CONSUME);
    assert(!strcmp(page->label(0), "1:5|") && strstr(page->label(5), "[OK]"));
    assert(page->activate(0, 1) == XPP_MENU_DYN_UP);
    assert(edits == 1 && shape_aspect_ratio_custom(added));
    assert(image_aspect_ratio_equal(added, IMAGE_ASPECT_RATIO(1, 5)));
    assert(!FM_TextEntry_active() && !FM_TextEntry_menuPresenting());

    open_editor("");
    for (unsigned int i = 0; i < sizeof keys / sizeof keys[0]; ++i)
        assert(page->activate(0, keys[i]) == XPP_MENU_DYN_CONSUME);
    assert(strstr(page->label(5), "[--]"));
    assert(page->activate(0, 1) == XPP_MENU_DYN_CONSUME && edits == 1);
    assert(page->activate(0, 9) == XPP_MENU_DYN_UP);

    open_editor("1:5");
    assert(!strcmp(page->label(0), "1:5|"));
    assert(page->activate(0, 4) == XPP_MENU_DYN_CONSUME);
    assert(page->activate(0, 1) == XPP_MENU_DYN_CONSUME);
    assert(!strcmp(page->label(0), "1:|"));
    assert(page->activate(0, 9) == XPP_MENU_DYN_UP);
    assert(edits == 1 && shape_aspect_ratio_custom(added));
    assert(answers == 3 && returns == 3);
    return 0;
}
