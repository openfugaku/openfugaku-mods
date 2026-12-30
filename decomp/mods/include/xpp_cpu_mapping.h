#ifndef FM_XPP_CPU_MAPPING_H
#define FM_XPP_CPU_MAPPING_H

/* ARMv7 short-descriptor, domain-zero identity sections. This read-only query
 * admits readable Normal memory; it performs no cache maintenance or
 * mapping change. AP[0] must be set, so access-flag mode is safe too. The caller owns/validates the table pointer and its lifetime. */
static int FM_XppCpu_identityNormalRange(const unsigned int *l1, unsigned int address,
                                   unsigned int bytes)
{
    unsigned int mb, last;
    if (!bytes || bytes - 1u > ~address) return 0;
    last = (address + bytes - 1u) >> 20;
    for (mb = address >> 20; mb <= last; ++mb) {
        unsigned int d = l1[mb], tex = (d >> 12) & 7u, cb = (d >> 2) & 3u;
        unsigned int pa = (d & (1u << 18))
            ? (d & 0xff000000u) | (mb << 20 & 0x00f00000u) : d & 0xfff00000u;
        if (((d & (1u << 18)) && (d & 0x00f00000u)) || !(d & 2u) || pa != mb << 20 || !(d & (1u << 10)) ||
            (d & 0x1e0u) || !((tex & 4u) || (tex == 1u && cb == 0u) ||
                                    (tex == 0u && (cb & 2u)))) return 0;
    }
    return 1;
}
#endif
