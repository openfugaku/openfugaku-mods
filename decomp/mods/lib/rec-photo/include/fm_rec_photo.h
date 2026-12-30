#ifndef FM_REC_PHOTO_H
#define FM_REC_PHOTO_H

struct FM_RecPhoto {
    char folder[14], name[13];
    unsigned int epoch;
};
int FM_RecPhoto_parse(struct FM_RecPhoto *out, const char *path, unsigned int epoch);
int FM_RecPhoto_metadata(unsigned char out[31], const struct FM_RecPhoto *photo, unsigned int size,
                         const unsigned char *jpeg, unsigned int available);

#endif
