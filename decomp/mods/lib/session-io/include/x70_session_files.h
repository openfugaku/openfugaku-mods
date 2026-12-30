#ifndef X70_SESSION_FILES_H
#define X70_SESSION_FILES_H
/* One mod owns the uncached buffer and its capacity, as in RAW sessions. */
extern unsigned char x70_file_buf[];
extern const unsigned int x70_file_capacity;
enum { X70_FILE_IDLE, X70_FILE_BUSY, X70_FILE_DONE, X70_FILE_FAILED };
extern volatile unsigned int x70_file_request,x70_file_state,x70_file_ops,x70_file_source;
extern volatile int x70_file_status,x70_file_handle,x70_file_bytes,x70_file_enqueue_status;
extern char x70_file_path[64];
/* Readable discovery record for the same open/read/close/rewrite/write/remove/list
 * entry used by normal ff80 sessions. ABI 3 adds create/truncate (9),
 * directory attributes (10) absolute seek (11) and nonzero truncation (12). Pointers refer to the mod's own memory. */
struct x70_file_api {
    unsigned int magic,version,build_tag;
    const unsigned int *capacity;
    volatile unsigned int *request,*state;
    volatile int *status,*bytes;
    char *path;unsigned char *buffer;
    volatile unsigned int *ops;volatile int *enqueue,*handle;
    volatile unsigned int *source;
    unsigned int reserved[2];
};
extern struct x70_file_api x70_file_api;
unsigned int x70_file(unsigned int argument);
void x70_file_service(void);
#endif
