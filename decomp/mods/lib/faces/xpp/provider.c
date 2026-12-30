/* Stock builds one list of at most ten faces for each consumer, sorts it by
 * size and distance from the center, and then keeps the previous main face
 * first while face_main_keep_enable is 1. The first face is the main face.
 * The sort call asks the chooser afterwards; a chosen face goes first with
 * stock's own move helper, and stock's keep step is off for as long as a
 * chooser answers with a face. No setting and no table of stock's changes. */
#include "x70mod.h"
#include "../include/fm_faces.h"

enum { LIST_RECORDS = 4, RECORD = 0xa0, CENTER_X = 0x4c, CENTER_Y = 0x4e, NO_PREVIOUS_FACE = 0xffff };
#define NO_CHOICE 0xffffffffu /* no center is this far out */
/* The sort measures distances from a center of 0xcc << 7. */
#define FRAME_WIDTH (2u * (0xccu << 7))

extern const char face_result_sort_call[];
extern void face_list_sort(unsigned char *list, unsigned int mode);
extern void face_list_move_to_front(unsigned int unused, unsigned char *list, unsigned int index);
extern volatile unsigned char face_main_keep_enable;
extern volatile unsigned short face_main_previous_id;

static volatile FM_FacesChooser current;
static unsigned char keep_saved, keep_off;
static volatile uint32_t chosen_center = NO_CHOICE; /* x, and y in the upper half: one store */

void FM_Faces_setChooser(FM_FacesChooser chooser)
{
    current = chooser;
}

int FM_Faces_chosen(struct FM_Face *face)
{
    const uint32_t center = chosen_center;
    if (center == NO_CHOICE) return 0;
    *face = (struct FM_Face){(uint16_t)center, (uint16_t)(center >> 16)};
    return 1;
}

unsigned int FM_Faces_frameWidth(void)
{
    return FRAME_WIDTH;
}

static uint16_t half(const unsigned char *record, unsigned int offset)
{
    return (uint16_t)(record[offset] | record[offset + 1] << 8);
}

static void stopKeeping(void)
{
    if (keep_off) return;
    keep_saved = face_main_keep_enable;
    face_main_keep_enable = 0;
    keep_off = 1;
}

static void keepAgain(void)
{
    if (!keep_off) return;
    face_main_keep_enable = keep_saved;
    face_main_previous_id = NO_PREVIOUS_FACE; /* stock's keep step starts from the first face */
    keep_off = 0;
}

static void sortAndChoose(unsigned char *list, unsigned int mode)
{
    const FM_FacesChooser chooser = current;
    struct FM_Face faces[FM_FACES_MAX];
    unsigned int i, count;
    int chosen;
    face_list_sort(list, mode);
    count = list[0] < FM_FACES_MAX ? list[0] : FM_FACES_MAX;
    for (i = 0; i < count; ++i) {
        const unsigned char *record = list + LIST_RECORDS + i * RECORD;
        faces[i] = (struct FM_Face){half(record, CENTER_X), half(record, CENTER_Y)};
    }
    chosen = chooser ? chooser(faces, count) : FM_FACES_CAMERA_CHOICE;
    if (chosen < 0 || (unsigned int)chosen >= count) {
        chosen_center = NO_CHOICE;
        keepAgain();
        return;
    }
    chosen_center = faces[chosen].x | (uint32_t)faces[chosen].y << 16;
    stopKeeping();
    if (chosen) face_list_move_to_front(0, list, (unsigned int)chosen);
}
FM_HOOK_BL(face_result_sort_call, sortAndChoose);
