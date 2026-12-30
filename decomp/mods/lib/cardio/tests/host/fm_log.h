#ifndef CARDIO_HOST_LOG_H
#define CARDIO_HOST_LOG_H
enum { FileRead_Begin = 1, FileWrite_Begin, FileDelete_Begin, DirectoryList_Begin, DirectoryCreate_Begin };
#define FM_LOG_PTR(p) ((unsigned int)(unsigned long)(p))
#define FM_LOG_TEXT(text, value) ((void)(text), (void)(value))
#define FM_LOG(event, owner, a, b) ((void)(event), (void)(owner), (void)(a), (void)(b), 0u)
#define FM_Log_write(event, subject, a, b, callback, invocation) \
    ((void)(event), (void)(subject), (void)(a), (void)(b), (void)(callback), (void)(invocation), 0u)
#define FM_Log_path(invocation, folder, name) ((void)(invocation), (void)(folder), (void)(name))
#endif
