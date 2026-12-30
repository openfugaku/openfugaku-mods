#include <string.h>

#include "fm_ft_xh_control.h"
#include "fm_ft_xh_platform.h"

/* pcie0_open.exe enforces:
 * - command buffer <= 255 bytes (byte 255 must be NUL)
 * - any '&' in the wire command triggers background execution without stdout
 * - popen() reads at most 255 bytes and writes (n + 1) bytes (including NUL) + 0-byte marker.
 *
 * To execute arbitrary commands safely with full stdout+stderr and exit codes:
 * 1. Stage /tmp/fm_r.sh using octal \046 for '&' so no '&' ever appears on /dev/isgc0.
 * 2. Write the user command into /tmp/fm_c.sh in <= 250-byte printf chunks.
 * 3. Run "sh /tmp/fm_r.sh", which writes combined stdout+stderr to /tmp/fm_o and replies ":<rc>".
 * 4. Read /tmp/fm_o in 220-byte chunks via "printf :; dd if=/tmp/fm_o bs=220 count=1 skip=N 2>/dev/null".
 */

#define READ_CHUNK_BYTES 200u
#define WIRE_BUF_BYTES 256u
#define REMOTE_PATH_MAX 96u
#define CLOCK_TIMEOUT_MS 5000u
#define STAGE_TIMEOUT_MS 5000u
#define DEFAULT_TIMEOUT_MS 10000u

static const char RUNNER_STAGE_PREFIX[] =
    "printf 'sh /tmp/fm_c.sh >/tmp/fm_o 2>\\0461 </dev/null\\nprintf :%%s:%%d \"$1\" $?\\n' >/tmp/fm_r.sh; printf :";
static const char BG_LAUNCH_CMD[] = "sh /tmp/fm_b.sh >/tmp/fm_bg.log 2>&1 </dev/null &";

static uint32_t cmd_seq;
static int ch0_desynced;

static uint32_t next_seq(void)
{
    if (++cmd_seq == 0u)
        cmd_seq = 1u;
    return cmd_seq;
}

static int valid_remote_path(const char *path)
{
    if (!path || path[0] == '\0')
        return 0;
    uint32_t n = 0;
    while (path[n] != '\0') {
        unsigned char c = (unsigned char)path[n];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                 c == '/' || c == '.' || c == '_' || c == '-';
        if (!ok || ++n > REMOTE_PATH_MAX)
            return 0;
    }
    return 1;
}

static uint32_t append_str(char *dst, uint32_t cap, uint32_t pos, const char *src)
{
    while (*src && pos < cap)
        dst[pos++] = *src++;
    return pos;
}

static uint32_t append_u32(char *dst, uint32_t cap, uint32_t pos, uint32_t value)
{
    char digits[12];
    uint32_t n = 0;
    do {
        digits[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value && n < sizeof(digits));
    while (n > 0 && pos < cap)
        dst[pos++] = digits[--n];
    return pos;
}

/* Check that buf begins with ":<seq>:" and return the prefix length, or 0 on mismatch. */
static uint32_t match_tag_prefix(const char *buf, uint32_t len, uint32_t seq)
{
    char tag[20];
    uint32_t tlen = 0;
    tag[tlen++] = ':';
    tlen = append_u32(tag, (uint32_t)sizeof(tag), tlen, seq);
    tag[tlen++] = ':';
    if (len < tlen || memcmp(buf, tag, tlen) != 0)
        return 0u;
    return tlen;
}

static int parse_tagged_int(const char *buf, uint32_t len, uint32_t seq, int32_t *out_value)
{
    /* pcie0_open.exe appends a NUL byte; strip trailing NULs/whitespace. */
    while (len > 0 && (buf[len - 1u] == '\0' || buf[len - 1u] == '\n' || buf[len - 1u] == '\r'))
        --len;
    uint32_t i = match_tag_prefix(buf, len, seq);
    if (i == 0u || i >= len)
        return -1;
    int neg = 0;
    if (buf[i] == '-') {
        neg = 1;
        ++i;
    }
    if (i >= len)
        return -1;
    uint32_t val = 0;
    for (; i < len; ++i) {
        if (buf[i] < '0' || buf[i] > '9')
            return -1;
        val = val * 10u + (uint32_t)(buf[i] - '0');
    }
    *out_value = neg ? -(int32_t)val : (int32_t)val;
    return 0;
}

static int checked_exchange(const char *cmd, uint32_t cmd_len, char *out, uint32_t out_cap,
                            uint32_t *out_len, uint32_t timeout_ms)
{
    if (ch0_desynced)
        return FM_FTXH_ERR_NOT_UP;
    int rc = FM_FtXhPlatform_ch0Exchange(cmd, cmd_len, out, out_cap, out_len, timeout_ms);
    if (rc == FM_FTXH_ERR_IO)
        ch0_desynced = 1;
    return rc;
}

/* Length of one byte encoded inside printf '...'. Escape '%' as '%%', and
 * octal-escape special chars, '&' (for pcie0_open.exe), and a leading '-' (so
 * printf never parses options). */
static uint32_t encoded_byte_len(uint8_t b, int at_chunk_start)
{
    if (b == '%')
        return 2u;
    if (at_chunk_start && b == '-')
        return 4u;
    if (b >= 0x20u && b <= 0x7eu && b != '\'' && b != '\\' && b != '&')
        return 1u;
    return 4u;
}

static uint32_t emit_encoded_byte(char *dst, uint32_t pos, uint8_t b, int at_chunk_start)
{
    if (b == '%') {
        dst[pos++] = '%';
        dst[pos++] = '%';
        return pos;
    }
    if (encoded_byte_len(b, at_chunk_start) == 1u) {
        dst[pos++] = (char)b;
        return pos;
    }
    dst[pos++] = '\\';
    dst[pos++] = (char)('0' + ((b >> 6) & 7u));
    dst[pos++] = (char)('0' + ((b >> 3) & 7u));
    dst[pos++] = (char)('0' + (b & 7u));
    return pos;
}

static int stage_runner(uint32_t timeout_ms)
{
    char wire[WIRE_BUF_BYTES];
    char reply[32];
    const uint32_t seq = next_seq();
    uint32_t pos = append_str(wire, sizeof(wire), 0, RUNNER_STAGE_PREFIX);
    pos = append_u32(wire, sizeof(wire), pos, seq);
    pos = append_str(wire, sizeof(wire), pos, ":0");
    wire[pos] = '\0';

    uint32_t rlen = 0;
    int32_t code = -1;
    int rc = checked_exchange(wire, pos, reply, sizeof(reply), &rlen, timeout_ms);
    if (rc != FM_FTXH_OK)
        return rc;
    if (parse_tagged_int(reply, rlen, seq, &code) != 0 || code != 0) {
        ch0_desynced = 1;
        return FM_FTXH_ERR_PROTOCOL;
    }
    FM_FtXhPlatform_noteRunnerReady(1);
    return FM_FTXH_OK;
}

static int write_encoded_file(const char *path, const uint8_t *data, uint32_t data_len,
                              int append, int trailing_newline, uint32_t timeout_ms)
{
    static const char PREFIX[] = "printf '";

    if (!valid_remote_path(path))
        return FM_FTXH_ERR_INVALID;

    char wire[WIRE_BUF_BYTES];
    char reply[32];
    uint32_t offset = 0;
    int first = !append;
    int wrote_newline = !trailing_newline;

    do {
        const uint32_t seq = next_seq();
        char suffix[160];
        uint32_t slen = 0;
        slen = append_str(suffix, sizeof(suffix), slen, first ? "' >" : "' >>");
        slen = append_str(suffix, sizeof(suffix), slen, path);
        slen = append_str(suffix, sizeof(suffix), slen, "; printf :");
        slen = append_u32(suffix, sizeof(suffix), slen, seq);
        slen = append_str(suffix, sizeof(suffix), slen, ":0");
        suffix[slen] = '\0';
        if (slen + sizeof(PREFIX) + 8u >= FM_FTXH_RAW_CMD_MAX)
            return FM_FTXH_ERR_INVALID;

        const uint32_t body_limit = FM_FTXH_RAW_CMD_MAX - slen;
        uint32_t pos = append_str(wire, sizeof(wire), 0, PREFIX);
        int at_start = 1;

        while (offset < data_len) {
            uint8_t b = data[offset];
            uint32_t need = encoded_byte_len(b, at_start);
            if (pos + need > body_limit)
                break;
            pos = emit_encoded_byte(wire, pos, b, at_start);
            ++offset;
            at_start = 0;
        }
        if (offset == data_len && !wrote_newline && pos + 2u <= body_limit) {
            wire[pos++] = '\\';
            wire[pos++] = 'n';
            wrote_newline = 1;
        }
        pos = append_str(wire, sizeof(wire), pos, suffix);
        wire[pos] = '\0';

        uint32_t rlen = 0;
        int32_t code = -1;
        int rc = checked_exchange(wire, pos, reply, sizeof(reply), &rlen, timeout_ms);
        if (rc != FM_FTXH_OK)
            return rc;
        if (parse_tagged_int(reply, rlen, seq, &code) != 0 || code != 0) {
            ch0_desynced = 1;
            return FM_FTXH_ERR_PROTOCOL;
        }
        first = 0;
    } while (offset < data_len || !wrote_newline);

    return FM_FTXH_OK;
}

static int stage_command_script(const char *cmd, uint32_t cmd_len, uint32_t timeout_ms)
{
    return write_encoded_file("/tmp/fm_c.sh", (const uint8_t *)cmd, cmd_len, 0, 1, timeout_ms);
}

static int read_file_block(const char *path, uint32_t skip, uint32_t bs, char *raw, uint32_t raw_cap,
                           uint32_t *payload_off, uint32_t *payload_len, uint32_t timeout_ms)
{
    char wire[WIRE_BUF_BYTES];
    const uint32_t seq = next_seq();
    uint32_t pos = 0;
    pos = append_str(wire, sizeof(wire), pos, "printf :");
    pos = append_u32(wire, sizeof(wire), pos, seq);
    pos = append_str(wire, sizeof(wire), pos, ":; dd if=");
    pos = append_str(wire, sizeof(wire), pos, path);
    pos = append_str(wire, sizeof(wire), pos, " bs=");
    pos = append_u32(wire, sizeof(wire), pos, bs);
    pos = append_str(wire, sizeof(wire), pos, " count=1 skip=");
    pos = append_u32(wire, sizeof(wire), pos, skip);
    pos = append_str(wire, sizeof(wire), pos, " 2>/dev/null");
    wire[pos] = '\0';

    if (pos > FM_FTXH_RAW_CMD_MAX)
        return FM_FTXH_ERR_INVALID;

    uint32_t rlen = 0;
    int rc = checked_exchange(wire, pos, raw, raw_cap, &rlen, timeout_ms);
    if (rc != FM_FTXH_OK)
        return rc;
    /* pcie0_open.exe always returns ":<seq>:" + payload + trailing NUL. */
    uint32_t plen = match_tag_prefix(raw, rlen, seq);
    if (plen == 0u || rlen <= plen) {
        ch0_desynced = 1;
        return FM_FTXH_ERR_PROTOCOL;
    }
    uint32_t n = rlen - plen;
    if (raw[rlen - 1u] == '\0')
        --n;
    *payload_off = plen;
    *payload_len = n;
    return FM_FTXH_OK;
}

static int read_output_chunk(uint32_t skip, uint32_t bs, char *raw, uint32_t raw_cap,
                             uint32_t *payload_off, uint32_t *payload_len, uint32_t timeout_ms)
{
    return read_file_block("/tmp/fm_o", skip, bs, raw, raw_cap, payload_off, payload_len, timeout_ms);
}

void FM_FtXh_status(FM_FtXhStatus *out)
{
    if (!out)
        return;
    FM_FtXhPlatform_status(out);
    if (ch0_desynced) {
        out->ch0_open = 0u;
        out->attached_stock = 0u;
    }
}

int FM_FtXh_up(uint32_t boot_timeout_ms)
{
    if (ch0_desynced)
        return FM_FTXH_ERR_NOT_UP;
    int rc = FM_FtXhPlatform_up(boot_timeout_ms);
    if (rc != FM_FTXH_OK)
        return rc;

    /* Sync FT-XH Linux clock when we brought up PCIe ourselves (best effort). */
    if (!FM_FtXhPlatform_isAttachedStock()) {
        char clock_cmd[64];
        char clock_reply[32];
        uint32_t rlen = 0;
        int clen = FM_FtXhPlatform_formatClockCommand(clock_cmd, sizeof(clock_cmd));
        if (clen > 0 && (uint32_t)clen <= FM_FTXH_RAW_CMD_MAX)
            (void)FM_FtXhPlatform_ch0Exchange(clock_cmd, (uint32_t)clen, clock_reply,
                                              sizeof(clock_reply), &rlen, CLOCK_TIMEOUT_MS);
    }

    if (!FM_FtXhPlatform_isRunnerReady()) {
        rc = stage_runner(STAGE_TIMEOUT_MS);
        if (rc != FM_FTXH_OK)
            return rc;
    }
    return FM_FTXH_OK;
}

int FM_FtXh_down(uint32_t off_timeout_ms)
{
    ch0_desynced = 0;
    FM_FtXhPlatform_noteRunnerReady(0);
    return FM_FtXhPlatform_down(off_timeout_ms);
}

int FM_FtXh_rawCommand(const char *cmd, uint32_t cmd_len, char *out, uint32_t out_cap,
                       uint32_t *out_len, uint32_t timeout_ms)
{
    if (!cmd || cmd_len == 0u)
        return FM_FTXH_ERR_INVALID;
    if (cmd_len > FM_FTXH_RAW_CMD_MAX)
        return FM_FTXH_ERR_CMD_TOO_LONG;
    if (out_cap > 0u && !out)
        return FM_FTXH_ERR_INVALID;
    if (timeout_ms == 0u)
        timeout_ms = DEFAULT_TIMEOUT_MS;

    uint32_t got = 0;
    int rc = checked_exchange(cmd, cmd_len, out, out_cap, &got, timeout_ms);
    if (rc != FM_FTXH_OK)
        return rc;
    /* Strip the trailing NUL that pcie0_open.exe appends on non-empty replies. */
    if (got > 0u && out && out[got - 1u] == '\0')
        --got;
    if (out && out_cap > 0u)
        out[got < out_cap ? got : out_cap - 1u] = '\0';
    if (out_len)
        *out_len = got;
    return FM_FTXH_OK;
}

int FM_FtXh_exec(const char *cmd, uint32_t cmd_len, char *out, uint32_t out_cap,
                 uint32_t *out_len, int32_t *exit_code, uint32_t *truncated, uint32_t timeout_ms)
{
    if (!cmd || cmd_len == 0u)
        return FM_FTXH_ERR_INVALID;
    if (cmd_len > FM_FTXH_EXEC_CMD_MAX)
        return FM_FTXH_ERR_CMD_TOO_LONG;
    if (out_cap > 0u && !out)
        return FM_FTXH_ERR_INVALID;
    if (ch0_desynced)
        return FM_FTXH_ERR_NOT_UP;
    if (timeout_ms == 0u)
        timeout_ms = DEFAULT_TIMEOUT_MS;
    if (out_len)
        *out_len = 0;
    if (exit_code)
        *exit_code = -1;
    if (truncated)
        *truncated = 0;
    if (out && out_cap > 0u)
        out[0] = '\0';

    if (!FM_FtXhPlatform_isRunnerReady()) {
        int rc = stage_runner(STAGE_TIMEOUT_MS);
        if (rc != FM_FTXH_OK)
            return rc;
    }

    int rc = stage_command_script(cmd, cmd_len, STAGE_TIMEOUT_MS);
    if (rc != FM_FTXH_OK)
        return rc;

    char exec_cmd[48];
    const uint32_t seq = next_seq();
    uint32_t epos = append_str(exec_cmd, sizeof(exec_cmd), 0, "sh /tmp/fm_r.sh ");
    epos = append_u32(exec_cmd, sizeof(exec_cmd), epos, seq);
    exec_cmd[epos] = '\0';

    char exec_reply[32];
    uint32_t exec_rlen = 0;
    int32_t code = -1;
    rc = checked_exchange(exec_cmd, epos, exec_reply, sizeof(exec_reply), &exec_rlen, timeout_ms);
    if (rc != FM_FTXH_OK)
        return rc;
    if (parse_tagged_int(exec_reply, exec_rlen, seq, &code) != 0) {
        ch0_desynced = 1;
        return FM_FTXH_ERR_PROTOCOL;
    }
    if (exit_code)
        *exit_code = code;

    if (!out || out_cap <= 1u)
        return FM_FTXH_OK;

    const uint32_t max_payload = out_cap - 1u;
    uint32_t total = 0;
    uint32_t skip = 0;
    uint32_t is_trunc = 0;
    char raw[WIRE_BUF_BYTES];

    while (1) {
        uint32_t off = 0, got = 0;
        rc = read_output_chunk(skip, READ_CHUNK_BYTES, raw, sizeof(raw), &off, &got, STAGE_TIMEOUT_MS);
        if (rc != FM_FTXH_OK)
            return rc;
        uint32_t room = max_payload - total;
        uint32_t copy = got <= room ? got : room;
        if (copy > 0u) {
            memcpy(out + total, raw + off, copy);
            total += copy;
        }
        if (got > room) {
            is_trunc = 1u;
            break;
        }
        if (got < READ_CHUNK_BYTES)
            break;
        if (total == max_payload) {
            /* Peek one byte past the buffer to report truncation accurately. */
            uint32_t poff = 0, peek = 0;
            rc = read_output_chunk(total, 1u, raw, sizeof(raw), &poff, &peek, STAGE_TIMEOUT_MS);
            if (rc != FM_FTXH_OK)
                return rc;
            if (peek > 0u)
                is_trunc = 1u;
            break;
        }
        ++skip;
    }

    out[total] = '\0';
    if (out_len)
        *out_len = total;
    if (truncated)
        *truncated = is_trunc;
    return FM_FTXH_OK;
}

int FM_FtXh_execBg(const char *cmd, uint32_t cmd_len, uint32_t timeout_ms)
{
    if (!cmd || cmd_len == 0u)
        return FM_FTXH_ERR_INVALID;
    if (cmd_len > FM_FTXH_EXEC_CMD_MAX)
        return FM_FTXH_ERR_CMD_TOO_LONG;
    if (ch0_desynced)
        return FM_FTXH_ERR_NOT_UP;
    if (timeout_ms == 0u)
        timeout_ms = DEFAULT_TIMEOUT_MS;

    int rc = write_encoded_file("/tmp/fm_b.sh", (const uint8_t *)cmd, cmd_len, 0, 1, STAGE_TIMEOUT_MS);
    if (rc != FM_FTXH_OK)
        return rc;

    char reply[32];
    uint32_t rlen = 0;
    rc = checked_exchange(BG_LAUNCH_CMD, (uint32_t)(sizeof(BG_LAUNCH_CMD) - 1u),
                          reply, sizeof(reply), &rlen, timeout_ms);
    if (rc != FM_FTXH_OK)
        return rc;
    if (rlen < 2u || reply[0] != 'O' || reply[1] != 'K') {
        ch0_desynced = 1;
        return FM_FTXH_ERR_PROTOCOL;
    }
    return FM_FTXH_OK;
}

int FM_FtXh_writeFileChunk(const char *remote_path, const void *data, uint32_t len,
                           int append, uint32_t timeout_ms)
{
    if (!valid_remote_path(remote_path) || (!data && len > 0u))
        return FM_FTXH_ERR_INVALID;
    if (ch0_desynced)
        return FM_FTXH_ERR_NOT_UP;
    if (timeout_ms == 0u)
        timeout_ms = DEFAULT_TIMEOUT_MS;
    return write_encoded_file(remote_path, (const uint8_t *)data, len, append, 0, timeout_ms);
}

int FM_FtXh_readFileChunk(const char *remote_path, uint32_t offset, void *out, uint32_t out_cap,
                          uint32_t *out_len, uint32_t *eof, uint32_t timeout_ms)
{
    if (!valid_remote_path(remote_path) || (out_cap > 0u && !out))
        return FM_FTXH_ERR_INVALID;
    if (ch0_desynced)
        return FM_FTXH_ERR_NOT_UP;
    if (timeout_ms == 0u)
        timeout_ms = DEFAULT_TIMEOUT_MS;
    if (out_len)
        *out_len = 0;
    if (eof)
        *eof = 0;
    if (out_cap == 0u)
        return FM_FTXH_OK;

    uint32_t total = 0;
    uint32_t at_eof = 0;
    char raw[WIRE_BUF_BYTES];

    while (total < out_cap) {
        const uint32_t cur = offset + total;
        const uint32_t block = cur / READ_CHUNK_BYTES;
        const uint32_t in_block = cur % READ_CHUNK_BYTES;
        uint32_t off = 0, got = 0;
        int rc = read_file_block(remote_path, block, READ_CHUNK_BYTES, raw, sizeof(raw), &off, &got, timeout_ms);
        if (rc != FM_FTXH_OK)
            return rc;
        if (got <= in_block) {
            at_eof = 1u;
            break;
        }
        uint32_t avail = got - in_block;
        uint32_t room = out_cap - total;
        uint32_t copy = avail <= room ? avail : room;
        memcpy((uint8_t *)out + total, raw + off + in_block, copy);
        total += copy;
        if (got < READ_CHUNK_BYTES) {
            at_eof = 1u;
            break;
        }
    }

    if (out_len)
        *out_len = total;
    if (eof)
        *eof = at_eof;
    return FM_FTXH_OK;
}

int FM_FtXh_channelOpen(uint32_t channel, uint32_t flags)
{
    return FM_FtXhPlatform_channelOpen(channel, flags);
}

int FM_FtXh_channelPoll(int handle, uint32_t timeout_ms)
{
    return FM_FtXhPlatform_channelPoll(handle, timeout_ms);
}

int64_t FM_FtXh_channelRead(int handle, void *buf, uint32_t len, uint32_t timeout_ms)
{
    return FM_FtXhPlatform_channelRead(handle, buf, len, timeout_ms);
}

int64_t FM_FtXh_channelWrite(int handle, const void *buf, uint32_t len, uint32_t timeout_ms)
{
    return FM_FtXhPlatform_channelWrite(handle, buf, len, timeout_ms);
}

int FM_FtXh_channelClose(int handle)
{
    return FM_FtXhPlatform_channelClose(handle);
}

void FM_FtXh_setWaitHook(void (*hook)(void))
{
    FM_FtXhPlatform_setWaitHook(hook);
}

int FM_FtXh_memoryReadable(uint64_t address, uint64_t length)
{
    return FM_FtXhPlatform_memoryReadable(address, length);
}

void FM_FtXh_cardVolumes(uint32_t *slot_a_state, uint32_t *slot_b_state)
{
    FM_FtXhPlatform_cardVolumes(slot_a_state, slot_b_state);
}

int FM_FtXh_cardStat(const char *path, uint64_t *size, uint8_t *attrs)
{
    return FM_FtXhPlatform_cardStat(path, size, attrs);
}

int FM_FtXh_cardDcimFolders(uint32_t drive_index, void *scratch, uint32_t scratch_bytes,
                            char *out, uint32_t out_cap, uint32_t *out_len)
{
    return FM_FtXhPlatform_cardDcimFolders(drive_index, scratch, scratch_bytes, out, out_cap, out_len);
}

int FM_FtXh_cardReadOpen(const char *path, FM_FtXhCardFile *file)
{
    return FM_FtXhPlatform_cardReadOpen(path, file);
}

int FM_FtXh_cardReadSeek(FM_FtXhCardFile *file, uint64_t offset)
{
    return FM_FtXhPlatform_cardReadSeek(file, offset);
}

int FM_FtXh_cardRead(FM_FtXhCardFile *file, void *buf, uint32_t len, uint32_t *got)
{
    return FM_FtXhPlatform_cardRead(file, buf, len, got);
}

int FM_FtXh_cardReadClose(FM_FtXhCardFile *file)
{
    return FM_FtXhPlatform_cardReadClose(file);
}
