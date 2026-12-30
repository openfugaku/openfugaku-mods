#include <assert.h>

#include "fm_movie_nr_xp5_rules.h"

int main(void)
{
    for (unsigned int movieClass = 0; movieClass < 10; movieClass++)
        for (int fromIq = 0; fromIq < 2; fromIq++)
            assert(FM_MovieNrXp5_changes(movieClass, fromIq)
                   == (fromIq && movieClass >= 2 && movieClass <= 6));
    return 0;
}
