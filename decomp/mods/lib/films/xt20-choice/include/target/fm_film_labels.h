#ifdef XPP_FILM_SIMS_CLASSIC_NEG_ONLY
#include "xpp_menu_stock.h"

XPP_MENU_TEXT(film_classic_neg_name, "CLASSIC Neg.");
XPP_MENU_TEXT(film_classic_neg_description, "Enhanced color with\nhard tonality to\nincrease image depth");

const struct xpp_menu_stock_label film_labels[] = {
    { .text = &film_classic_neg_name, .detail = &film_classic_neg_description },
};
#else
#include "../film_labels_xt20.generated.c"
#endif
