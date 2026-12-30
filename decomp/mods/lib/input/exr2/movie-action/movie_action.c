/* Fn actions use stock's priority queue, which bypasses the ordinary reader.
 * Intercept the resolved movie action, never the reassignable physical Fn key. */
#include "../../include/fm_input_movie.h"

#define MOVIE_KEY 51u
#define MOVIE_COMMAND 0x110

FM_EVENT_DEFINE(FM_MovieActionAsked);

int FM_InputMovieAction_asked(unsigned int event, int command, unsigned int phase)
{
    int taken = 0;
    const struct FM_MovieActionAsked asked = {phase, &taken};
    if (event != MOVIE_KEY || command != MOVIE_COMMAND) return 0;
    FM_MovieActionAsked_emit(&asked);
    return taken;
}
