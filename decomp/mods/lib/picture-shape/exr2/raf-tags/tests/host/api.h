/* Host build of lib/picture-shape/exr2/raf-tags: only the serializer boundary is needed. */
#ifndef RAF_METADATA_HOST_API_H
#define RAF_METADATA_HOST_API_H
int raf_write_tag_records(const unsigned char *source, unsigned char *destination,
                          const unsigned short *tags, unsigned int tag_count);
#endif

