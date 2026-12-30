#include "fm_seven_segment.h"

#include <assert.h>

int main(void)
{
    struct FM_SevenSegment m;
    struct FM_SevenSegmentStroke strokes[FM_SEVEN_SEGMENT_MAX];
    unsigned int core, halo;

    /* Metrics: 20 pixels tall, 11 wide, a 2-pixel stroke, and a gap that
     * clears twice the halo. */
    FM_SevenSegment_init(&m, 20);
    assert(m.height == 20 && m.width == 11 && m.thickness == 2);
    assert(m.narrow == 4 && m.space == 5);
    assert(m.gap == 2 * m.halo + 2);

    /* The shortest request still draws 12-pixel digits. */
    FM_SevenSegment_init(&m, 3);
    assert(m.height == 12);
    FM_SevenSegment_init(&m, 20);

    /* Cells: digits, space, apostrophe and colon; anything else is 0. */
    assert(FM_SevenSegment_cellWidth(&m, '0') == m.width);
    assert(FM_SevenSegment_cellWidth(&m, ' ') == m.space);
    assert(FM_SevenSegment_cellWidth(&m, ':') == m.narrow);
    assert(FM_SevenSegment_cellWidth(&m, '\'') == m.narrow);
    assert(FM_SevenSegment_cellWidth(&m, 'A') == 0);
    assert(FM_SevenSegment_textWidth(&m, "12") == 2 * m.width + m.gap);
    assert(FM_SevenSegment_textWidth(&m, "1A") == 0);

    /* An 8 lights every segment; 1 lights the two right ones; the colon is
     * two dots. */
    assert(FM_SevenSegment_glyph(&m, '8', strokes) == 7);
    assert(FM_SevenSegment_glyph(&m, '1', strokes) == 2);
    assert(FM_SevenSegment_glyph(&m, ':', strokes) == 2);
    assert(FM_SevenSegment_glyph(&m, ' ', strokes) == 0);

    /* The middle bar's center is solid; the cell's corner is not. */
    unsigned int count = FM_SevenSegment_glyph(&m, '8', strokes);
    FM_SevenSegment_coverage(strokes, count, m.cell_q / 2, m.height_q / 2, m.halo * FM_SEVEN_SEGMENT_Q, &core, &halo);
    assert(core == 255 && halo == 0);
    FM_SevenSegment_coverage(strokes, count, 0, 0, m.halo * FM_SEVEN_SEGMENT_Q, &core, &halo);
    assert(core == 0);

    /* Just outside the middle bar the core lightens and the halo starts. */
    FM_SevenSegment_coverage(strokes, count, m.cell_q / 2, m.height_q / 2 + m.half_q + 1,
                             m.halo * FM_SEVEN_SEGMENT_Q, &core, &halo);
    assert(core > 0 && core < 255 && halo > 0);

    /* The grown outline covers one more pixel than the core alone. */
    assert(FM_SevenSegment_grown(strokes, count, m.cell_q / 2, m.height_q / 2 + m.half_q + 1,
                                 FM_SEVEN_SEGMENT_Q) == 255);
    return 0;
}
