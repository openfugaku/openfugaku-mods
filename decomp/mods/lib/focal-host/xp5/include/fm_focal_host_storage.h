#ifndef FM_FOCAL_HOST_STORAGE_H
#define FM_FOCAL_HOST_STORAGE_H

/* How much of a page's own memory (FM_FocalPage.storage) the host has taken,
 * for a diagnostic page: its size, the bytes of live blocks now and the most
 * they have been since the start. Three loads of the counts the storage keeps
 * at every take and give; nothing is walked. X-Processor 5 only: elsewhere
 * the storage is not the page's. */
struct FM_FocalHostStorageUse {
    unsigned int bytes, used, peak;
};
void FM_FocalHost_storageUse(struct FM_FocalHostStorageUse *out);

#endif
