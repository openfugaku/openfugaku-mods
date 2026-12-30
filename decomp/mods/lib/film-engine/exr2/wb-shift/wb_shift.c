/* WB SHIFT on the X100VI's films: the X100VI 1.31 factor words replace this body's at the same step.
 * Both bodies run gain' = (gain * word + 0x200) >> 10 on their own
 * configuration words; the reader takes the two steps only, so the record's geometry stage, whose state holds
 * the still's film, brackets its call. */
#include <stdint.h>
#include "fm_event.h"
#include "fm_still_passes.h"
#include "x70mod.h"
#include "../include/fm_film_exr2.h"
#include "settings/profile_calibration_factors.h"

int record_process_capture_triplets(void *state, void *first, void *second, short *first_adjustment,
                                    short *second_adjustment, int preview);
void s53c_get_delta_factors(int red, int blue, struct s53c_factor_triplet *output);
void s53c_build_profile_factors(const struct s53c_factor_request *input, struct s53c_factor_set *output);
int rec_process_geometry_stage(void *context);

/* Q10, steps -9..9, red then blue: X100VI 1.31 configuration keys 0xf565..0xf5ab; step 0 is the routine's
 * literal. */
const unsigned short film_wb_shift_words[2][19] = {
    {554, 641, 735, 782, 834, 892, 913, 945, 977, 1024, 1050, 1088, 1124, 1159, 1242, 1315, 1417, 1612, 1896},
    {587, 665, 755, 800, 852, 904, 932, 953, 990, 1024, 1041, 1064, 1095, 1120, 1169, 1225, 1278, 1398, 1534},
};

X70_SHARED static volatile unsigned int x100vi_film;
/* The words of the last replaced read, red | blue << 16, for walkthroughs to observe. */
X70_SHARED volatile unsigned int film_wb_shift_applied;

/* The picture's stored film is an X100VI film. */
int film_wb_shift_ported(unsigned int stored)
{
    FM_FilmId film;
    FM_FilmLook look;
    return FM_FilmExr2_lookOf(stored, &film, &look) == FM_FILM_ADDED && film == stored && look.ported;
}

int film_wb_shift_record(void *state, void *first, void *second, short *first_adjustment,
                         short *second_adjustment, int preview)
{
    int result;
    x100vi_film = (unsigned int)film_wb_shift_ported(FM_FilmExr2_captureFilm(state));
    result = record_process_capture_triplets(state, first, second, first_adjustment, second_adjustment, preview);
    x100vi_film = 0;
    return result;
}

void film_wb_shift_factors(int red, int blue, struct s53c_factor_triplet *output)
{
    s53c_get_delta_factors(red, blue, output);
    if (!x100vi_film)
        return;
    if ((unsigned int)(red + 9) < 19)
        output->pair.first = film_wb_shift_words[0][red + 9];
    if ((unsigned int)(blue + 9) < 19)
        output->pair.second = film_wb_shift_words[1][blue + 9];
    film_wb_shift_applied = output->pair.first | (unsigned int)output->pair.second << 16;
}

FM_HOOK_CALL(rec_process_geometry_stage, record_process_capture_triplets, 1, film_wb_shift_record);
FM_HOOK_CALL(s53c_build_profile_factors, s53c_get_delta_factors, 1, film_wb_shift_factors);
