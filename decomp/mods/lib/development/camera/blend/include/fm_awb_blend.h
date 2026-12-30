#ifndef FM_AWB_BLEND_H
#define FM_AWB_BLEND_H

void FM_Development_latch(const void *request, unsigned int lane, int wb);
int FM_Development_blend(const void *request, unsigned int lane, const unsigned char **rows,
                         unsigned short *positions, const unsigned char nodes[8]);

#endif
