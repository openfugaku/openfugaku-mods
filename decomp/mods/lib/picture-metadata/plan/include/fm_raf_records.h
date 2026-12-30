#ifndef FM_RAF_RECORDS_H
#define FM_RAF_RECORDS_H

unsigned char *FM_PictureMetadata_rafField(unsigned char *tags, int size, unsigned int tag,
                                   unsigned int length);
unsigned int FM_PictureMetadata_read16(const unsigned char *value);
void FM_PictureMetadata_write16(unsigned char *value, unsigned int number);
int FM_PictureMetadata_appendRaf(unsigned char *tags, int size, unsigned int tag,
                         const unsigned char *value, unsigned int length);
#endif
