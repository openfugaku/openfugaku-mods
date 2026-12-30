#ifndef FM_FILM_STILL_EXR2_H
#define FM_FILM_STILL_EXR2_H

/* The brightness gain table: eleven words of two 16-bit gains, 0x304..0x32c. */
#define FM_FILM_GAIN_CONTROLS 22

/* The gain stage of a development whose film has an X100VI row carried at its
 * own 40 controls (film_toe_rows): what the stage loaded, the film's own
 * curve, the row and slot, HIGHLIGHT and SHADOW in half steps, and whether
 * D RANGE PRIORITY STRONG replaced the row. */
struct FM_FilmStillGain {
    unsigned short gain[FM_FILM_GAIN_CONTROLS];
    unsigned short points[28];
    unsigned short film_points[28];
    unsigned char segments[9];
    unsigned char film_segments[9];
    unsigned char row, slot, strong, carried;
    signed char h, s;
};

/* A stock film's HIGHLIGHT or SHADOW past +2 (h or s above 4 half steps): the
 * +2 controls in `gain` continue along its X100VI row. */
void FM_FilmExr2_extendTone(void *options, unsigned short *gain, int h, int s);

/* The film of the MakerNote being written or last written, for its tags. */
extern volatile unsigned int film_capture_selected;

#endif
