#ifndef X70_DIRECTORY_H
#define X70_DIRECTORY_H
/* Keep the scan in uncached shared memory until all callbacks complete.
 * Each scan owns its cursor; overlapping mod scans are refused.
 * Request the next row from the entry callback; it runs synchronously on the
 * storage task. Continue through the terminal callback, or call
 * x70_directory_stop from the entry callback: no further callback comes then. */
struct find_first_payload { void (*callback)(int); void *context; char path[32], pattern[16]; unsigned int option; };
struct find_next_payload { void (*callback)(int); unsigned int context; };

struct x70_directory_scan {
    void (*callback)(int);
    struct find_first_payload first;
    struct find_next_payload next;
    unsigned char details[0x68];
    unsigned int filter, scan_started, scan_continue;
    unsigned char cursor[0x88];
};
/* Directory includes the drive. Filter 0 selects files; filter 2 includes
 * files and directories. */
int x70_directory_first(struct x70_directory_scan *scan, const char *folder,
                        const char *pattern, unsigned int filter, void (*callback)(int));
int x70_directory_next(struct x70_directory_scan *scan, void (*callback)(int));
void x70_directory_stop(struct x70_directory_scan *scan);
void x70_directory_entry_name(const unsigned char *details, char *out);
/* Find or create one folder level: stock storage_submit_name's request
 * (0x2c1e), with a payload the caller keeps until `callback` runs. */
struct x70_directory_create { void (*callback)(int); char path[32]; unsigned char option, unused[3]; };
int x70_directory_create(struct x70_directory_create *request, const char *path, void (*callback)(int));
#endif
