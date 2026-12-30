#ifndef FM_XPP_STILL_STOCK_H
#define FM_XPP_STILL_STOCK_H

/* Select the request and scratch bindings of the checked stock adapter. */
#if defined(XPP_TARGET_X100F_212_H) || defined(XP4_TARGET)
#include "xpp_still_cached.h"
#else
#include "xpp_still_request.h"
#endif

#endif
