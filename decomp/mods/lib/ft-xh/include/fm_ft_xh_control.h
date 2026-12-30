#ifndef FM_FT_XH_CONTROL_H
#define FM_FT_XH_CONTROL_H

#include <stdint.h>

enum {
    FM_FTXH_OK = 0,
    FM_FTXH_ERR_INVALID = -1,
    FM_FTXH_ERR_NO_GRIP = -2,
    FM_FTXH_ERR_NOT_FTXH = -3,
    FM_FTXH_ERR_STOCK_BUSY = -4,
    FM_FTXH_ERR_POWER_TIMEOUT = -5,
    FM_FTXH_ERR_PCIE_INIT = -6,
    FM_FTXH_ERR_OPEN_CH0 = -7,
    FM_FTXH_ERR_NOT_UP = -8,
    FM_FTXH_ERR_IO = -9,
    FM_FTXH_ERR_PROTOCOL = -10,
    FM_FTXH_ERR_CMD_TOO_LONG = -11,
    FM_FTXH_ERR_TEARDOWN = -12,
    FM_FTXH_ERR_NOT_FOUND = -13,
    FM_FTXH_ERR_DENIED = -14,
};

/* Raw /dev/isgc0 commands sent to pcie0_open.exe must stay below its 256-byte buffer. */
#define FM_FTXH_RAW_CMD_MAX 250u
#define FM_FTXH_RAW_REPLY_MAX 256u
/* Chunked shell commands staged into /tmp/fm_c.sh may contain arbitrary bytes including '&'. */
#define FM_FTXH_EXEC_CMD_MAX 4096u

typedef struct FM_FtXhStatus {
    uint32_t grip_attached;       /* 1 if any vertical grip is attached (Micon reg 0x0e bit 12) */
    uint32_t is_ft_xh;            /* 1 if attached grip is FT-XH (Micon reg 0x40 bit 7 == 0) */
    uint32_t power_ready;         /* 1 if FT-XH Linux/PCIe is powered and ready (reg 0x41 bit 14) */
    uint32_t stock_transport;     /* stock linux_transport: 0 local Linux, 1 FT-XH PCIe */
    uint32_t stock_pcie_service;  /* stock linux_service_flags[0] */
    uint32_t stock_local_service; /* stock linux_service_flags[1] */
    uint32_t stock_pcie_state;    /* stock network_pcie_state */
    uint32_t stock_net_process;   /* stock network_ui_status[0] */
    uint32_t stock_net_function;  /* stock network_ui_status[1] */
    uint32_t pcie_error;          /* stock linux_pcie_error */
    uint32_t owned_power;         /* 1 if FM_FtXh_up powered the FT-XH on */
    uint32_t owned_pcie;          /* 1 if FM_FtXh_up initialized direct PCIe RC */
    uint32_t ch0_open;            /* 1 if direct /dev/isgc0 handle is open */
    uint32_t attached_stock;      /* 1 if sharing stock's active /dev/isgc0 under mutex 0xd7 */
    uint32_t runner_ready;        /* 1 if /tmp/fm_r.sh has been staged on FT-XH */
    uint32_t reserved;
} FM_FtXhStatus;
_Static_assert(sizeof(FM_FtXhStatus) == 64, "FM_FtXhStatus layout");

/* Read live attachment, power, stock ownership and direct PCIe state. */
void FM_FtXh_status(FM_FtXhStatus *out);

/* Power on the FT-XH if needed, initialize direct PCIe ISGC without flipping
 * stock's linux_transport, open /dev/isgc0, sync clock and stage the runner.
 * If stock already owns FT-XH PCIe, attaches cleanly to stock's /dev/isgc0. */
int FM_FtXh_up(uint32_t boot_timeout_ms);

/* Close direct /dev/isgc0, tear down PCIe and power off the FT-XH if owned.
 * If attached to stock's PCIe link, detaches without disturbing stock. */
int FM_FtXh_down(uint32_t off_timeout_ms);

/* Send one raw command (< 251 bytes) over /dev/isgc0 directly to pcie0_open.exe.
 * Note: pcie0_open.exe backgrounds any command containing '&' and returns "OK". */
int FM_FtXh_rawCommand(const char *cmd, uint32_t cmd_len, char *out, uint32_t out_cap,
                       uint32_t *out_len, uint32_t timeout_ms);

/* Execute an arbitrary root shell command on the FT-XH (up to FM_FTXH_EXEC_CMD_MAX
 * bytes, any characters including '&', quotes, pipes, newlines). Captures combined
 * stdout+stderr into out (NUL-terminated when out_cap > 0) and returns the shell
 * exit code in *exit_code. */
int FM_FtXh_exec(const char *cmd, uint32_t cmd_len, char *out, uint32_t out_cap,
                 uint32_t *out_len, int32_t *exit_code, uint32_t *truncated, uint32_t timeout_ms);

/* Stage an arbitrary command (up to FM_FTXH_EXEC_CMD_MAX bytes) and launch it
 * detached in the background on the FT-XH without blocking /dev/isgc0. */
int FM_FtXh_execBg(const char *cmd, uint32_t cmd_len, uint32_t timeout_ms);

/* Binary-safe chunked file write to the FT-XH over /dev/isgc0 (handles NUL bytes
 * and arbitrary binary payloads). When append == 0, truncates/creates remote_path;
 * when append != 0, appends to remote_path. */
int FM_FtXh_writeFileChunk(const char *remote_path, const void *data, uint32_t len,
                           int append, uint32_t timeout_ms);

/* Binary-safe chunked file read from the FT-XH over /dev/isgc0 starting at byte
 * offset. Writes up to out_cap bytes into out, sets *out_len to bytes read, and
 * sets *eof = 1 once end-of-file is reached. */
int FM_FtXh_readFileChunk(const char *remote_path, uint32_t offset, void *out, uint32_t out_cap,
                          uint32_t *out_len, uint32_t *eof, uint32_t timeout_ms);

/* Direct access to /dev/isgc1..15 DMA channels while direct PCIe is active. */
int FM_FtXh_channelOpen(uint32_t channel, uint32_t flags);
int FM_FtXh_channelPoll(int handle, uint32_t timeout_ms);
int64_t FM_FtXh_channelRead(int handle, void *buf, uint32_t len, uint32_t timeout_ms);
int64_t FM_FtXh_channelWrite(int handle, const void *buf, uint32_t len, uint32_t timeout_ms);
int FM_FtXh_channelClose(int handle);

/* Optional hook invoked cooperatively while waiting for a /dev/isgc0 reply. */
void FM_FtXh_setWaitHook(void (*hook)(void));

/* Safe camera RAM readability check (page-table validated normal memory only). */
int FM_FtXh_memoryReadable(uint64_t address, uint64_t length);

/* Camera CFexpress (A:, drive 0) and SD card (B:, drive 1) read-only access. */
typedef struct FM_FtXhCardFile {
    uint32_t handle;
    uint8_t is_dcf;
    uint8_t open;
    uint8_t pad[2];
} FM_FtXhCardFile;

void FM_FtXh_cardVolumes(uint32_t *slot_a_state, uint32_t *slot_b_state);
int FM_FtXh_cardStat(const char *path, uint64_t *size, uint8_t *attrs);
int FM_FtXh_cardDcimFolders(uint32_t drive_index, void *scratch, uint32_t scratch_bytes,
                            char *out, uint32_t out_cap, uint32_t *out_len);
int FM_FtXh_cardReadOpen(const char *path, FM_FtXhCardFile *file);
int FM_FtXh_cardReadSeek(FM_FtXhCardFile *file, uint64_t offset);
int FM_FtXh_cardRead(FM_FtXhCardFile *file, void *buf, uint32_t len, uint32_t *got);
int FM_FtXh_cardReadClose(FM_FtXhCardFile *file);

#endif
