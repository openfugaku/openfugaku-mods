#ifndef FM_JPEG_OUTPUT_H
#define FM_JPEG_OUTPUT_H

/* A frame reserves the largest request, bounded by the provider's ceiling.
 * Zero stock bytes means the operation is unavailable. */
typedef unsigned int FM_StillJpegDemand(unsigned int stock);
int FM_StillJpeg_registerDemand(FM_StillJpegDemand *demand);
unsigned int FM_StillJpeg_demanded(unsigned int stock, unsigned int ceiling);

struct metadata_request;

/* The capacity a uniquely owned main output allocation holds after destination
 * (its prefix and the 64-byte alignment reserve taken off), or 0. */
unsigned int jpeg_owned_output_capacity(unsigned int destination);
/* Sets the request's DMA capacity and acceptance bound to capacity, and its
 * retry target to stock's ratios of it. */
void jpeg_prepare_output_bound(struct metadata_request *request, unsigned int capacity);
/* The scale to encode the next attempt of a request with, after stock proposed one. */
int jpeg_preview_retry(struct metadata_request *request, int scale);
#endif
