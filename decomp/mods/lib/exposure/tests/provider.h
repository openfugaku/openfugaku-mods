/* What the contract test drives: each provider's way to have stock decide an
 * exposure and publish one. All values are centi-EV. */
#ifndef PROVIDER_H
#define PROVIDER_H

#include <stdbool.h>

enum mode { MODE_PROGRAM, MODE_SHUTTER, MODE_APERTURE, MODE_MANUAL, MODE_MOVIE };

struct stock {
    enum mode mode;
    int frame_rate;
    bool fixed_iso;
    /* The aperture set, x 100. Live view holds the lens open. */
    unsigned int f_number;
};

/* The gain limit of a recorded movie frame. */
#define GAIN_LIMIT 300

/* Stock chose tv and gain for one frame; the provider may move them. */
void provider_decide(const struct stock *stock, short *tv, short *gain);
/* Stock published the exposure in use. `need` is the Tv - gain a recording at
 * the aperture set settles on in this light. */
void provider_publish(const struct stock *stock, int need);

#endif
