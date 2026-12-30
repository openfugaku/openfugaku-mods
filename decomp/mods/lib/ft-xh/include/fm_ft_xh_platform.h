#ifndef FM_FT_XH_PLATFORM_H
#define FM_FT_XH_PLATFORM_H

#include <stdint.h>

#include "fm_ft_xh_control.h"

/* Target-specific backend implemented per processor (e.g. xp5). */
void FM_FtXhPlatform_status(FM_FtXhStatus *out);
int FM_FtXhPlatform_up(uint32_t boot_timeout_ms);
int FM_FtXhPlatform_down(uint32_t off_timeout_ms);
int FM_FtXhPlatform_ch0Exchange(const char *cmd, uint32_t cmd_len, char *out, uint32_t out_cap,
                                uint32_t *out_len, uint32_t timeout_ms);
int FM_FtXhPlatform_formatClockCommand(char *out, uint32_t cap);
void FM_FtXhPlatform_noteRunnerReady(int ready);
int FM_FtXhPlatform_isRunnerReady(void);
int FM_FtXhPlatform_isAttachedStock(void);

typedef void (*FM_FtXhWaitHook)(void);

int FM_FtXhPlatform_channelOpen(uint32_t channel, uint32_t flags);
int FM_FtXhPlatform_channelPoll(int handle, uint32_t timeout_ms);
int64_t FM_FtXhPlatform_channelRead(int handle, void *buf, uint32_t len, uint32_t timeout_ms);
int64_t FM_FtXhPlatform_channelWrite(int handle, const void *buf, uint32_t len, uint32_t timeout_ms);
int FM_FtXhPlatform_channelClose(int handle);
void FM_FtXhPlatform_setWaitHook(FM_FtXhWaitHook hook);

int FM_FtXhPlatform_memoryReadable(uint64_t address, uint64_t length);

void FM_FtXhPlatform_cardVolumes(uint32_t *slot_a_state, uint32_t *slot_b_state);
int FM_FtXhPlatform_cardStat(const char *path, uint64_t *size, uint8_t *attrs);
int FM_FtXhPlatform_cardDcimFolders(uint32_t drive_index, void *scratch, uint32_t scratch_bytes,
                                    char *out, uint32_t out_cap, uint32_t *out_len);
int FM_FtXhPlatform_cardReadOpen(const char *path, FM_FtXhCardFile *file);
int FM_FtXhPlatform_cardReadSeek(FM_FtXhCardFile *file, uint64_t offset);
int FM_FtXhPlatform_cardRead(FM_FtXhCardFile *file, void *buf, uint32_t len, uint32_t *got);
int FM_FtXhPlatform_cardReadClose(FM_FtXhCardFile *file);

/* RTOS helpers for hosting an FT-XH worker task without target-specific bindings. */
int FM_FtXhPlatform_startWorker(void (*entry)(void), void *stack, uint32_t bytes);
void FM_FtXhPlatform_sleep(uint32_t milliseconds);
uint32_t FM_FtXhPlatform_ticks(void);
void FM_FtXhPlatform_keepAwake(void);

#endif
