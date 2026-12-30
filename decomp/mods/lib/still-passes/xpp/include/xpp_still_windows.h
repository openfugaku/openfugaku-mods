#ifndef XPP_STILL_WINDOWS_H
#define XPP_STILL_WINDOWS_H
/* Optional per-body list of source windows. A body that knows the exact memory its still planes can come from
 * (the slots of the firmware's picture pools) defines XPP_STILL_SOURCE_WINDOWS as a flat list of lo, hi pairs
 * (lo0, hi0, lo1, hi1, ...: the form a generated target's list define renders), hi exclusive. A plane is accepted when source .. source + stride * rows lies inside one listed window. Bodies that
 * leave it undefined keep the two-bank test (XPP_STILL_BANK0/1).
 *
 * XPP_STILL_STRIDE_WINDOWS beside it is a flat list of lo, hi, stride: memory that is accepted for planes of that row
 * length (bytes) only. The X-T4 names the image pool there with 0x3400, the rows of Clarity's output: with
 * lib/fast-clarity the encoder reads a size L photo from that output itself. No plane of stock's has those rows. */
#ifdef XPP_STILL_SOURCE_WINDOWS
static int xpp_still_in_windows(unsigned int source, unsigned int stride, unsigned int rows)
{
    static const unsigned int windows[] = {XPP_STILL_SOURCE_WINDOWS};
    unsigned int i;
    for (i = 0; i + 1 < sizeof windows / sizeof windows[0]; i += 2)
        if (source >= windows[i] && source < windows[i + 1] && (windows[i + 1] - source) / stride >= rows)
            return 1;
#ifdef XPP_STILL_STRIDE_WINDOWS
    {
        static const unsigned int strided[] = {XPP_STILL_STRIDE_WINDOWS};
        for (i = 0; i + 2 < sizeof strided / sizeof strided[0]; i += 3)
            if (stride == strided[i + 2] && source >= strided[i] && source < strided[i + 1] &&
                (strided[i + 1] - source) / stride >= rows)
                return 1;
    }
#endif
    return 0;
}
#endif
#endif
