#ifndef FUJIMOD_REPORT_SNAPSHOT_H
#define FUJIMOD_REPORT_SNAPSHOT_H

#define REPORT_SNAPSHOT_MAGIC 0x31504e53U
#define REPORT_SNAPSHOT_SPANS 9
#define REPORT_SNAPSHOT_BLOCK_BYTES 65536U
#define REPORT_SNAPSHOT_SAVED_BYTES 0x1a4
enum { REPORT_SNAPSHOT_IDLE, REPORT_SNAPSHOT_QUEUED,
       REPORT_SNAPSHOT_COPYING, REPORT_SNAPSHOT_READY, REPORT_SNAPSHOT_FAILED,
       REPORT_SNAPSHOT_FROZEN, REPORT_SNAPSHOT_COMPRESSING };
enum { REPORT_SNAPSHOT_CAPTURE=1, REPORT_SNAPSHOT_RELEASE=2, REPORT_SNAPSHOT_CAPTURE_COMPRESSED=3 };
struct report_snapshot_span { unsigned int source,offset,bytes; };
/* Host writes command/engine first, then requested's low byte last (1..255).
 * All output fields and copied pixels are owned by the camera until RELEASE.
 * completed is published last. One host operation may be outstanding. */
struct report_snapshot_mailbox {
    unsigned int magic,abi;
    volatile unsigned int command,engine,requested,completed;
    volatile unsigned int phase;
    volatile int status;
    unsigned int capture_sequence,data,bytes,count;
    /* ABI 2: encoding 0 retains raw pixels; encoding 1 stores independent
     * blocks with 16-byte length/codec/CRC32 headers. Spans always use raw
     * offsets. Raw fallback has blocks=block_bytes=0. */
    unsigned int raw_bytes,blocks,encoding,block_bytes;
    struct report_snapshot_span spans[REPORT_SNAPSHOT_SPANS];
    unsigned char saved[REPORT_SNAPSHOT_SAVED_BYTES];
};
extern struct report_snapshot_mailbox report_snapshot;
void report_snapshot_service(void);
int report_snapshot_pending(void);
#endif
