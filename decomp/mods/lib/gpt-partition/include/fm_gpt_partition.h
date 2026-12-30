/* GPT partition lookup for a mount that only understands MBR. */
#ifndef FM_GPT_PARTITION_H
#define FM_GPT_PARTITION_H

/* Reads one 512-byte sector into sector; 0 is success. */
typedef int (*FM_GptRead)(void *context, unsigned int lba, unsigned char *sector);

/* sector holds LBA 0. If its first MBR entry is the protective type 0xEE and the GPT is valid, returns the first
 * sector of the first Basic Data partition whose start fits in 32 bits. Any other disk, and any read that fails or
 * entry that does not fit, returns fallback, so an MBR disk or a bare volume is unchanged. The sector buffer is
 * overwritten with the GPT header and the first entry sector. */
unsigned int FM_GptPartitionStart(unsigned char *sector, unsigned int fallback, FM_GptRead read, void *context);

#endif
