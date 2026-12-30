#ifndef DIRECTORY_HOST_API_H
#define DIRECTORY_HOST_API_H
struct FsDirectoryCreate;
struct FsDirectoryCursor;
struct StorageCommand;
int fs_parse_directory_path(const unsigned char *, struct FsDirectoryCreate *, int, int);
int fs_get_volume_write_state(int);
int fs_find_fat_path(struct FsDirectoryCreate *);
int fs_find_exfat_path(struct FsDirectoryCreate *, int);
int fs_scan_fat_directory(struct FsDirectoryCursor *);
int fs_scan_exfat_directory(struct FsDirectoryCursor *);
int storage_translate_file_status(unsigned short, int);
int storage_check_media_ready(int);
int storage_send_request_packet(struct StorageCommand *);
unsigned int dispatch_current_task(void);
void storage_format_fat_timestamp(char *output, const void *timestamp, unsigned int subsecond);
#endif
