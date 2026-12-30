/* X-T20 rows on the shared live slider: every stock scale (one value per row)
 * and the four display adjustments, whose page shows the live image behind the
 * slider with the panel following each step.
 *
 * A stock scale's steps already carry the captions stock shows ("0".."10",
 * "+5".."-5"), so the shared page keeps the action's value text and range; the
 * row supplies the title and the artwork beside it, as the section lists draw
 * them. */
#include "../live_slider.h"
#include "fm_xpp_menu_rows.h"
#include "focal_components.h"
#include "../menu_rows.h"
#include "x70_glyphs.h"
#include "xpp_focal_menu.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_lists.h"
#include "sections.h"
#include <string.h>

/* menu_model: the row's stock caption icon, moved out of the label into the
 * icon column when the caption leads with a pictogram. */
extern void FM_XppFocal_rowLeadingIcon(const struct menu_table *table,
                                         const struct menu_resource *record,
                                         unsigned int key, struct Focal_Row *row);
/* The model's value list behind the page: a closed slider closes it too. */
extern void FM_XppFocal_ownListClose(void);
extern int FM_XppFocal_sliderLivePreview(void);
extern int FM_XppFocal_sliderNeedsFinder(void);
/* The row the open slider belongs to, and its stock page. */
static const struct menu_table *xpp_focal_slider_table;
static unsigned int xpp_focal_slider_raw;
static struct Focalized_LiveSlider xpp_focal_slider;
static uint32_t xpp_focal_slider_row = ~0u;
static int xpp_focal_slider_ready;

/* The row `row` is a scale: remember its stock record and answer the slider
 * the page draws it with. A row that is not a scale shows no slider. */
const struct Focalized_LiveSlider *Focalized_menuSlider(uint32_t row)
{
    const struct menu_table *table, *child;
    unsigned int raw;
    if (xpp_focal_slider_row == row) return xpp_focal_slider_ready ? &xpp_focal_slider : 0;
    xpp_focal_slider_row = row;
    xpp_focal_slider_ready = 0;
    xpp_focal_slider_table = 0;
    if (!FM_XppMenu_sectionLocation(row, &table, &raw) || !table ||
        raw >= FM_XppStock_tableRows(table))
        return 0;
    child = (const struct menu_table *)table->rows[raw].child;
    if (!child || FM_XppStock_childKind(child, child->id) != FM_XPP_CHILD_AXIS) return 0;
    xpp_focal_slider_table = table;
    xpp_focal_slider_raw = raw;
    memset(&xpp_focal_slider, 0, sizeof xpp_focal_slider);
    /* A scale a value row of a list opens is titled with the setting's own
     * caption (EVF BRIGHTNESS, not MANUAL), as the X70 titles its sliders;
     * the setting's row also names the icon. A page's row keeps its own. */
    {
        const struct menu_table *owner = 0;
        unsigned int title_raw = 0;
        const unsigned int caption = FM_XppStock_listTitle(table, &owner, &title_raw);
        if (caption) {
            xpp_focal_slider_table = owner;
            xpp_focal_slider_raw = title_raw;
            xpp_focal_slider.title_resource = caption;
        } else {
            xpp_focal_slider.title_resource = FM_XppStock_rowCaptionResource(table, raw);
        }
    }
    xpp_focal_slider_ready = 1;
    return &xpp_focal_slider;
}

/* The row's stock caption and the icon its caption or record declares. */
void Focalized_menuSliderContent(struct Focal_SliderContent *out,
                                 const struct Focalized_LiveSlider *slider, int level)
{
    struct Focal_Row row;
    char text[FOCAL_TEXT_BYTES];
    (void)level;
    out->live_image = FM_XppFocal_sliderLivePreview();
    /* Stock's words. The slider stays: with VIEW MODE on LCD ONLY the
     * viewfinder may not take over when the eye comes near. */
    if (FM_XppFocal_sliderNeedsFinder()) Focal_textSet(&out->message, "CHECK THE FINDER");
    if (!xpp_focal_slider_table || !slider->title_resource ||
        !FM_XppStock_rowText(slider->title_resource, text))
        return;
    memset(&row, 0, sizeof row);
    Focal_textSet(&row.label, text);
    FM_XppFocal_rowLeadingIcon(xpp_focal_slider_table,
                                 &xpp_focal_slider_table->resources[xpp_focal_slider_raw],
                                 (unsigned int)xpp_focal_slider_table->rows[xpp_focal_slider_raw].key,
                                 &row);
    out->title = row.label;
    out->title_artwork = row.icon_vector;
    out->title_icon.utf8[0] = 0;
    if (row.icon_glyph)
        out->title_icon.utf8[x70_utf8_encode(out->title_icon.utf8,
                                             (unsigned int)row.icon_glyph)] = 0;
    out->hints[0] = (struct Focal_FooterHint){FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"};
    out->hints[1] = (struct Focal_FooterHint){FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"};
}

/* The page reports its step and its end, for the tools that read the open
 * scale. They name its row as stock lists it (highest value first); the slider
 * counts its steps up from the lowest value. */
void Focalized_menuSliderShown(FM_MenuId row, int count, int step, int opened)
{
    volatile struct FM_XppFocalAxisProbe *probe = &FM_XppFocal_axisProbe;
    (void)row;
    probe->active = 1;
    probe->count = count > 0 ? (unsigned int)count : 0u;
    probe->index = count > 0 && step >= 0 && step < count ?
        (unsigned int)(count - 1 - step) : 0u;
    if (opened) ++probe->opens;
}

void Focalized_menuSliderClosed(FM_MenuId row)
{
    volatile struct FM_XppFocalAxisProbe *probe = &FM_XppFocal_axisProbe;
    (void)row;
    probe->active = 0;
    probe->count = 0;
    probe->index = 0;
    /* A display adjustment's page is transparent while its scale is open;
     * the closed scale brings the page back. */
    FM_XppFocal_ownListClose();
}
