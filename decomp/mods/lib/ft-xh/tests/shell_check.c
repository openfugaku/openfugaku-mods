/* Host C check of lib/ft-xh's /dev/isgc0 chunked shell protocol against a strict
 * pcie0_open.exe simulator backed by real /bin/sh. */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fm_ft_xh_control.h"
#include "fm_ft_xh_platform.h"

static int failures;

static void check_int(const char *name, int got, int want)
{
    if (got != want) {
        printf("FAIL %s: got %d want %d\n", name, got, want);
        failures++;
    }
}

static void check_u32(const char *name, uint32_t got, uint32_t want)
{
    if (got != want) {
        printf("FAIL %s: got %u want %u\n", name, got, want);
        failures++;
    }
}

static void check_mem(const char *name, const void *got, uint32_t got_len,
                      const void *want, uint32_t want_len)
{
    if (got_len != want_len || (want_len > 0 && memcmp(got, want, want_len) != 0)) {
        printf("FAIL %s: len got %u want %u\n", name, got_len, want_len);
        failures++;
    }
}

/* Mock platform state mimicking pcie0_open.exe on /dev/isgc0. */
static struct {
    char tmpdir[128];
    int up;
    int attached_stock;
    int runner_ready;
    int clock_calls;
    int exchange_calls;
    int force_rc;
    int force_bad_reply;
    int allow_ampersand;
    int queue_timeout_once;
    int has_queued_late_reply;
    char queued_late_reply[256];
    uint32_t queued_late_len;
    const char *inject_reply;
    char last_wire[256];
} mock;

static void replace_tmp_paths(const char *in, uint32_t in_len, char *out, size_t out_cap)
{
    size_t pos = 0;
    for (uint32_t i = 0; i < in_len && pos + 1 < out_cap;) {
        if (i + 8 <= in_len && memcmp(in + i, "/tmp/fm_", 8) == 0) {
            int n = snprintf(out + pos, out_cap - pos, "%s/fm_", mock.tmpdir);
            if (n > 0)
                pos += (size_t)n;
            i += 8;
        } else {
            out[pos++] = in[i++];
        }
    }
    out[pos] = '\0';
}

void FM_FtXhPlatform_status(FM_FtXhStatus *out)
{
    memset(out, 0, sizeof(*out));
    out->grip_attached = 1;
    out->is_ft_xh = 1;
    out->power_ready = mock.up ? 1u : 0u;
    out->attached_stock = mock.attached_stock ? 1u : 0u;
    out->ch0_open = (mock.up && !mock.attached_stock) ? 1u : 0u;
    out->runner_ready = mock.runner_ready ? 1u : 0u;
}

int FM_FtXhPlatform_up(uint32_t boot_timeout_ms)
{
    (void)boot_timeout_ms;
    mock.up = 1;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_down(uint32_t off_timeout_ms)
{
    (void)off_timeout_ms;
    mock.up = 0;
    mock.attached_stock = 0;
    mock.has_queued_late_reply = 0;
    mock.queue_timeout_once = 0;
    mock.inject_reply = NULL;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_formatClockCommand(char *out, uint32_t cap)
{
    const char *cmd = "ftsys-datetime.sh set 20261226103000";
    size_t len = strlen(cmd);
    if (len + 1 > cap)
        return -1;
    memcpy(out, cmd, len + 1);
    return (int)len;
}

void FM_FtXhPlatform_noteRunnerReady(int ready)
{
    mock.runner_ready = ready ? 1 : 0;
}

int FM_FtXhPlatform_isRunnerReady(void)
{
    return mock.runner_ready;
}

int FM_FtXhPlatform_isAttachedStock(void)
{
    return mock.attached_stock;
}

int FM_FtXhPlatform_ch0Exchange(const char *cmd, uint32_t cmd_len, char *out, uint32_t out_cap,
                                uint32_t *out_len, uint32_t timeout_ms)
{
    (void)timeout_ms;
    mock.exchange_calls++;
    if (out_len)
        *out_len = 0;
    if (mock.force_rc != FM_FTXH_OK)
        return mock.force_rc;
    if (!mock.up)
        return FM_FTXH_ERR_NOT_UP;

    /* Enforce pcie0_open.exe 255-byte buffer rule (byte 255 must be NUL). */
    if (cmd_len == 0u || cmd_len > 255u) {
        printf("FAIL wire len %u exceeds pcie0_open.exe 255-byte cap\n", cmd_len);
        failures++;
        return FM_FTXH_ERR_PROTOCOL;
    }
    memcpy(mock.last_wire, cmd, cmd_len);
    mock.last_wire[cmd_len] = '\0';

    if (mock.inject_reply != NULL) {
        const char *rep = mock.inject_reply;
        mock.inject_reply = NULL;
        uint32_t n = (uint32_t)strlen(rep) + 1u;
        if (out && out_cap > 0u)
            memcpy(out, rep, n < out_cap ? n : out_cap);
        if (out_len)
            *out_len = n;
        return FM_FTXH_OK;
    }

    if (mock.has_queued_late_reply) {
        /* Simulated serial link: a late reply from a previously timed-out command arrives next! */
        mock.has_queued_late_reply = 0;
        uint32_t n = mock.queued_late_len;
        if (out && out_cap > 0u)
            memcpy(out, mock.queued_late_reply, n < out_cap ? n : out_cap);
        if (out_len)
            *out_len = n;
        return FM_FTXH_OK;
    }

    if (mock.force_bad_reply) {
        const char bad[] = "NG";
        uint32_t n = sizeof(bad);
        if (out && out_cap > 0)
            memcpy(out, bad, n < out_cap ? n : out_cap);
        if (out_len)
            *out_len = n;
        return FM_FTXH_OK;
    }

    if (strncmp(cmd, "ftsys-datetime.sh set ", 22) == 0) {
        mock.clock_calls++;
        /* Stock script prints nothing -> 0-byte reply. */
        return FM_FTXH_OK;
    }

    /* Enforce pcie0_open.exe '&' background rule (0x401894 strrchr(cmd, '&')). */
    if (memchr(cmd, '&', cmd_len) != NULL) {
        if (!mock.allow_ampersand &&
            strcmp(mock.last_wire, "sh /tmp/fm_b.sh >/tmp/fm_bg.log 2>&1 </dev/null &") != 0) {
            printf("FAIL wire command contained '&': %s\n", mock.last_wire);
            failures++;
        }
        if (strcmp(mock.last_wire, "sh /tmp/fm_b.sh >/tmp/fm_bg.log 2>&1 </dev/null &") == 0) {
            /* Simulate system(...) executing /tmp/fm_b.sh detached. */
            char bg_cmd[256];
            snprintf(bg_cmd, sizeof(bg_cmd), "sh %s/fm_b.sh >%s/fm_bg.log 2>&1 </dev/null",
                     mock.tmpdir, mock.tmpdir);
            (void)system(bg_cmd);
        }
        const char ok[] = "OK";
        uint32_t n = sizeof(ok);
        if (out && out_cap > 0)
            memcpy(out, ok, n < out_cap ? n : out_cap);
        if (out_len)
            *out_len = n;
        return FM_FTXH_OK;
    }

    /* Execute via real /bin/sh with /tmp/fm_* rewritten into mock.tmpdir. */
    char rewritten[1024];
    replace_tmp_paths(cmd, cmd_len, rewritten, sizeof(rewritten));
    FILE *fp = popen(rewritten, "r");
    if (!fp)
        return FM_FTXH_ERR_IO;

    /* Enforce pcie0_open.exe 255-byte fread + trailing NUL (0x401bc0..0x401c5c). */
    char buf[256];
    size_t n = fread(buf, 1, 255, fp);
    (void)pclose(fp);
    if (n > 0) {
        buf[n] = '\0';
        uint32_t wire_len = (uint32_t)(n + 1u);
        if (mock.queue_timeout_once && strncmp(cmd, "sh /tmp/fm_r.sh ", 16) == 0) {
            /* Simulate a command timeout whose reply arrives late on the next exchange. */
            mock.queue_timeout_once = 0;
            memcpy(mock.queued_late_reply, buf, wire_len);
            mock.queued_late_len = wire_len;
            mock.has_queued_late_reply = 1;
            return FM_FTXH_ERR_IO;
        }
        if (out && out_cap > 0u)
            memcpy(out, buf, wire_len < out_cap ? wire_len : out_cap);
        if (out_len)
            *out_len = wire_len;
    } else if (out_len) {
        *out_len = 0u;
    }
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_channelOpen(uint32_t channel, uint32_t flags)
{
    (void)flags;
    return (int)channel;
}

int64_t FM_FtXhPlatform_channelRead(int handle, void *buf, uint32_t len, uint32_t timeout_ms)
{
    (void)handle;
    (void)buf;
    (void)timeout_ms;
    return (int64_t)len;
}

int64_t FM_FtXhPlatform_channelWrite(int handle, const void *buf, uint32_t len, uint32_t timeout_ms)
{
    (void)handle;
    (void)buf;
    (void)timeout_ms;
    return (int64_t)len;
}

int FM_FtXhPlatform_channelClose(int handle)
{
    (void)handle;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_channelPoll(int handle, uint32_t timeout_ms)
{
    (void)handle;
    (void)timeout_ms;
    return 0;
}

void FM_FtXhPlatform_setWaitHook(FM_FtXhWaitHook hook)
{
    (void)hook;
}

int FM_FtXhPlatform_memoryReadable(uint64_t address, uint64_t length)
{
    return (address != 0u && length > 0u) ? 1 : 0;
}

void FM_FtXhPlatform_cardVolumes(uint32_t *slot_a_state, uint32_t *slot_b_state)
{
    if (slot_a_state)
        *slot_a_state = 4u;
    if (slot_b_state)
        *slot_b_state = 4u;
}

int FM_FtXhPlatform_cardStat(const char *path, uint64_t *size, uint8_t *attrs)
{
    if (!path || path[0] == '\0')
        return FM_FTXH_ERR_INVALID;
    if (size)
        *size = 1234u;
    if (attrs)
        *attrs = 0x20u;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_cardDcimFolders(uint32_t drive_index, void *scratch, uint32_t scratch_bytes,
                                    char *out, uint32_t out_cap, uint32_t *out_len)
{
    (void)drive_index;
    (void)scratch;
    (void)scratch_bytes;
    const char *sample = "100_FUJI\n";
    uint32_t n = (uint32_t)strlen(sample);
    if (n > out_cap)
        n = out_cap;
    if (out && n > 0u)
        memcpy(out, sample, n);
    if (out_len)
        *out_len = n;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_cardReadOpen(const char *path, FM_FtXhCardFile *file)
{
    if (!path || !file)
        return FM_FTXH_ERR_INVALID;
    memset(file, 0, sizeof(*file));
    file->handle = 7u;
    file->open = 1u;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_cardReadSeek(FM_FtXhCardFile *file, uint64_t offset)
{
    (void)offset;
    return (file && file->open) ? FM_FTXH_OK : FM_FTXH_ERR_INVALID;
}

int FM_FtXhPlatform_cardRead(FM_FtXhCardFile *file, void *buf, uint32_t len, uint32_t *got)
{
    if (!file || !file->open || (!buf && len > 0u))
        return FM_FTXH_ERR_INVALID;
    if (buf && len > 0u)
        memset(buf, 0x5au, len);
    if (got)
        *got = len;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_cardReadClose(FM_FtXhCardFile *file)
{
    if (file)
        file->open = 0u;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_startWorker(void (*entry)(void), void *stack, uint32_t bytes)
{
    (void)entry;
    (void)stack;
    (void)bytes;
    return 0;
}

void FM_FtXhPlatform_sleep(uint32_t milliseconds)
{
    (void)milliseconds;
}

uint32_t FM_FtXhPlatform_ticks(void)
{
    return 0;
}

void FM_FtXhPlatform_keepAwake(void)
{
}

static void run_exec(const char *name, const char *cmd, const char *want_out,
                     uint32_t want_len, int32_t want_rc)
{
    char out[4096];
    uint32_t out_len = 9999;
    int32_t exit_code = -99;
    uint32_t truncated = 99;
    int rc = FM_FtXh_exec(cmd, (uint32_t)strlen(cmd), out, sizeof(out),
                          &out_len, &exit_code, &truncated, 5000);
    check_int(name, rc, FM_FTXH_OK);
    check_int(name, exit_code, want_rc);
    check_u32(name, truncated, 0);
    check_mem(name, out, out_len, want_out, want_len);
}

int main(void)
{
    snprintf(mock.tmpdir, sizeof(mock.tmpdir), "/tmp/fm_ftxh_test_%ld", (long)getpid());
    char mkcmd[256];
    snprintf(mkcmd, sizeof(mkcmd), "mkdir -p %s", mock.tmpdir);
    if (system(mkcmd) != 0)
        return 1;

    /* 1. Lifecycle: up syncs clock and stages runner; down clears runner_ready. */
    check_int("up", FM_FtXh_up(5000), FM_FTXH_OK);
    check_int("up clock sync", mock.clock_calls, 1);
    check_int("up runner ready", mock.runner_ready, 1);

    FM_FtXhStatus st;
    FM_FtXh_status(&st);
    check_u32("status ch0_open", st.ch0_open, 1);
    check_u32("status runner_ready", st.runner_ready, 1);

    /* Attached stock mode skips clock sync. */
    check_int("down", FM_FtXh_down(5000), FM_FTXH_OK);
    check_int("down clears runner", mock.runner_ready, 0);
    mock.attached_stock = 1;
    check_int("up attached", FM_FtXh_up(5000), FM_FTXH_OK);
    check_int("attached skips clock sync", mock.clock_calls, 1);
    check_int("attached stages runner", mock.runner_ready, 1);
    mock.attached_stock = 0;

    /* 2. Basic shell commands, stderr capture, exit codes, and empty output. */
    run_exec("simple echo", "echo hello", "hello\n", 6, 0);
    run_exec("exit code", "echo fail; exit 42", "fail\n", 5, 42);
    run_exec("stderr capture", "echo out; echo err >&2", "out\nerr\n", 8, 0);
    run_exec("empty output", "true", "", 0, 0);

    /* 3. Shell metacharacters including '&', '&&', quotes, '%', backslashes, leading '-'. */
    run_exec("ampersand and &&", "true && echo ok 2>&1", "ok\n", 3, 0);
    run_exec("quotes and percent", "printf '%s:%d:%%\\n' 'a b' \"$((2+3))\"", "a b:5:%\n", 8, 0);
    run_exec("leading dash", "-n 2>/dev/null; printf -- '-n ok\\n'", "-n ok\n", 6, 0);
    run_exec("multiline script", "x='hello world'\necho \"$x\" | tr a-z A-Z", "HELLO WORLD\n", 12, 0);

    /* 4. Multi-chunk staging and chunk-boundary trailing newline stress test. */
    {
        /* Exercise every command length around body_limit (250 - 26 = 224) so the
         * trailing-newline boundary case (pos == body_limit - 1 and body_limit) runs. */
        for (uint32_t pad = 205; pad <= 235; ++pad) {
            char cmd[300];
            uint32_t n = 0;
            memcpy(cmd, "echo ", 5);
            n = 5;
            while (n < pad)
                cmd[n++] = 'A';
            cmd[n] = '\0';
            char want[300];
            uint32_t wlen = pad - 5u;
            memset(want, 'A', wlen);
            want[wlen++] = '\n';
            run_exec("chunk boundary", cmd, want, wlen, 0);
        }

        /* Long multi-chunk command (> 650 bytes) with '&' spanning chunk boundaries. */
        char long_cmd[800];
        uint32_t pos = 0;
        pos += (uint32_t)snprintf(long_cmd + pos, sizeof(long_cmd) - pos, "true");
        for (int i = 0; i < 40; ++i)
            pos += (uint32_t)snprintf(long_cmd + pos, sizeof(long_cmd) - pos, " && printf %d", i % 10);
        char want[64];
        for (int i = 0; i < 40; ++i)
            want[i] = (char)('0' + (i % 10));
        run_exec("multi-chunk >650B with &&", long_cmd, want, 40, 0);
    }

    /* 5. Multi-chunk output (> 700 bytes), exact buffer fit, and truncation detection. */
    {
        char expected[700];
        for (int i = 0; i < 700; ++i)
            expected[i] = (char)('a' + (i % 26));
        const char *gen = "i=0; while [ $i -lt 700 ]; do "
                          "printf abcdefghijklmnopqrstuvwxyz; i=$((i+26)); done | dd bs=1 count=700 2>/dev/null";
        run_exec("multi-chunk 700B output", gen, expected, 700, 0);

        /* Exact multiple of 220 (440 bytes) in a 441-byte buffer -> NOT truncated. */
        const char *gen440 = "i=0; while [ $i -lt 440 ]; do printf X; i=$((i+1)); done";
        char exact_out[441];
        uint32_t len = 0, trunc = 9;
        int32_t ec = -1;
        check_int("exact 440 rc", FM_FtXh_exec(gen440, (uint32_t)strlen(gen440), exact_out,
                                               sizeof(exact_out), &len, &ec, &trunc, 5000),
                  FM_FTXH_OK);
        check_u32("exact 440 len", len, 440);
        check_u32("exact 440 not truncated", trunc, 0);

        /* 441 bytes in a 441-byte buffer (max_payload = 440) -> truncated == 1 via peek! */
        const char *gen441 = "i=0; while [ $i -lt 441 ]; do printf X; i=$((i+1)); done";
        check_int("peek 441 rc", FM_FtXh_exec(gen441, (uint32_t)strlen(gen441), exact_out,
                                              sizeof(exact_out), &len, &ec, &trunc, 5000),
                  FM_FTXH_OK);
        check_u32("peek 441 len", len, 440);
        check_u32("peek 441 truncated", trunc, 1);

        /* Truncation mid-chunk (buffer 100 bytes for 440 bytes output). */
        char small_out[100];
        check_int("small trunc rc", FM_FtXh_exec(gen440, (uint32_t)strlen(gen440), small_out,
                                                 sizeof(small_out), &len, &ec, &trunc, 5000),
                  FM_FTXH_OK);
        check_u32("small trunc len", len, 99);
        check_u32("small trunc flag", trunc, 1);
    }

    /* 6. Raw command API & validation. */
    {
        char raw[64];
        uint32_t rlen = 99;
        check_int("raw echo", FM_FtXh_rawCommand("echo raw", 8, raw, sizeof(raw), &rlen, 5000),
                  FM_FTXH_OK);
        check_mem("raw echo body", raw, rlen, "raw\n", 4);

        check_int("raw empty", FM_FtXh_rawCommand("true", 4, raw, sizeof(raw), &rlen, 5000),
                  FM_FTXH_OK);
        check_u32("raw empty len", rlen, 0);

        mock.allow_ampersand = 1;
        check_int("raw bg", FM_FtXh_rawCommand("sleep 0 &", 9, raw, sizeof(raw), &rlen, 5000),
                  FM_FTXH_OK);
        check_mem("raw bg reply", raw, rlen, "OK", 2);
        mock.allow_ampersand = 0;

        char too_long[300];
        memset(too_long, 'a', sizeof(too_long));
        check_int("raw too long", FM_FtXh_rawCommand(too_long, FM_FTXH_RAW_CMD_MAX + 1u, raw,
                                                     sizeof(raw), &rlen, 5000),
                  FM_FTXH_ERR_CMD_TOO_LONG);
        check_int("raw invalid", FM_FtXh_rawCommand(NULL, 0, raw, sizeof(raw), &rlen, 5000),
                  FM_FTXH_ERR_INVALID);
    }

    /* 7. Error handling, timeout desync recovery, stale-tag rejection & runner re-staging. */
    {
        char out[64];
        uint32_t len = 0, trunc = 0;
        int32_t ec = 0;
        check_int("exec too long", FM_FtXh_exec("a", FM_FTXH_EXEC_CMD_MAX + 1u, out, sizeof(out),
                                                &len, &ec, &trunc, 5000),
                  FM_FTXH_ERR_CMD_TOO_LONG);

        mock.force_bad_reply = 1;
        check_int("bad reply protocol error", FM_FtXh_exec("echo hi", 7, out, sizeof(out),
                                                           &len, &ec, &trunc, 5000),
                  FM_FTXH_ERR_PROTOCOL);
        mock.force_bad_reply = 0;
        /* Link must refuse further commands until down/up after protocol desync. */
        check_int("refuse after protocol error", FM_FtXh_exec("exit 7", 6, out, sizeof(out),
                                                              &len, &ec, &trunc, 5000),
                  FM_FTXH_ERR_NOT_UP);
        check_int("recover down 1", FM_FtXh_down(5000), FM_FTXH_OK);
        check_int("recover up 1", FM_FtXh_up(5000), FM_FTXH_OK);

        mock.force_rc = FM_FTXH_ERR_IO;
        check_int("io error propagation", FM_FtXh_exec("echo hi", 7, out, sizeof(out),
                                                       &len, &ec, &trunc, 5000),
                  FM_FTXH_ERR_IO);
        mock.force_rc = FM_FTXH_OK;
        check_int("refuse after io error", FM_FtXh_exec("exit 7", 6, out, sizeof(out),
                                                        &len, &ec, &trunc, 5000),
                  FM_FTXH_ERR_NOT_UP);
        check_int("recover down 2", FM_FtXh_down(5000), FM_FTXH_OK);
        check_int("recover up 2", FM_FtXh_up(5000), FM_FTXH_OK);

        /* Late reply after a timed-out command must NEVER be returned as the next command's exit 0! */
        mock.queue_timeout_once = 1;
        check_int("timeout returns IO", FM_FtXh_exec("echo stale", 10, out, sizeof(out),
                                                     &len, &ec, &trunc, 5000),
                  FM_FTXH_ERR_IO);
        check_int("late reply refused until down/up", FM_FtXh_exec("exit 7", 6, out, sizeof(out),
                                                                   &len, &ec, &trunc, 5000),
                  FM_FTXH_ERR_NOT_UP);
        FM_FtXhStatus st_desync;
        FM_FtXh_status(&st_desync);
        check_u32("desync clears ch0_open", st_desync.ch0_open, 0u);
        check_int("recover down 3", FM_FtXh_down(5000), FM_FTXH_OK);
        check_int("recover up 3", FM_FtXh_up(5000), FM_FTXH_OK);
        run_exec("exit 7 after recovery", "exit 7", "", 0, 7);

        /* Defense-in-depth: an out-of-sequence stale tag is rejected even without a prior timeout. */
        mock.inject_reply = ":1:0";
        check_int("stale tag rejected", FM_FtXh_exec("exit 7", 6, out, sizeof(out),
                                                     &len, &ec, &trunc, 5000),
                  FM_FTXH_ERR_PROTOCOL);
        check_int("refuse after stale tag", FM_FtXh_exec("exit 7", 6, out, sizeof(out),
                                                         &len, &ec, &trunc, 5000),
                  FM_FTXH_ERR_NOT_UP);
        check_int("recover down 4", FM_FtXh_down(5000), FM_FTXH_OK);
        check_int("recover up 4", FM_FtXh_up(5000), FM_FTXH_OK);

        /* Re-stage automatically if runner_ready was cleared. */
        mock.runner_ready = 0;
        run_exec("auto restage", "echo restaged", "restaged\n", 9, 0);
        check_int("auto restaged flag", mock.runner_ready, 1);
    }

    /* 8. Binary-safe chunked file write/append/read (including NUL, high bytes, unaligned offset). */
    {
        uint8_t payload[600];
        for (uint32_t i = 0; i < sizeof(payload); ++i)
            payload[i] = (uint8_t)(i & 0xffu); /* includes 0x00, '&', '\'', '%', '\\', 0x80..0xff */
        check_int("writeFile part1", FM_FtXh_writeFileChunk("/tmp/fm_bin.dat", payload, 310, 0, 5000),
                  FM_FTXH_OK);
        check_int("writeFile part2",
                  FM_FtXh_writeFileChunk("/tmp/fm_bin.dat", payload + 310, 290, 1, 5000),
                  FM_FTXH_OK);

        uint8_t readback[600];
        uint32_t rlen = 0, eof = 9;
        check_int("readFile aligned",
                  FM_FtXh_readFileChunk("/tmp/fm_bin.dat", 0, readback, 400, &rlen, &eof, 5000),
                  FM_FTXH_OK);
        check_u32("readFile part1 len", rlen, 400);
        check_u32("readFile part1 not eof", eof, 0);

        uint32_t rlen2 = 0, eof2 = 9;
        /* Unaligned offset 400 (400 % 220 == 180) tests in-block slicing! */
        check_int("readFile unaligned",
                  FM_FtXh_readFileChunk("/tmp/fm_bin.dat", 400, readback + 400, 300, &rlen2, &eof2, 5000),
                  FM_FTXH_OK);
        check_u32("readFile part2 len", rlen2, 200);
        check_u32("readFile part2 eof", eof2, 1);
        check_mem("binary roundtrip", readback, 600, payload, 600);

        /* Reject unsafe remote paths containing shell metacharacters. */
        check_int("reject bad path space",
                  FM_FtXh_writeFileChunk("/tmp/a b", "x", 1, 0, 5000), FM_FTXH_ERR_INVALID);
        check_int("reject bad path semi",
                  FM_FtXh_readFileChunk("/tmp/a;id", 0, readback, 10, &rlen, &eof, 5000),
                  FM_FTXH_ERR_INVALID);
    }

    /* 9. Background command launch via execBg. */
    {
        const char *bg = "echo bg_started && echo bg_done >/tmp/fm_bg_mark";
        check_int("execBg rc", FM_FtXh_execBg(bg, (uint32_t)strlen(bg), 5000), FM_FTXH_OK);
        run_exec("execBg effect", "cat /tmp/fm_bg_mark", "bg_done\n", 8, 0);
    }

    /* 10. Portable wrappers for poll, memory readability, and card read/stat/DCIM. */
    {
        check_int("channelPoll", FM_FtXh_channelPoll(1, 10), 0);
        check_int("memoryReadable ok", FM_FtXh_memoryReadable(0x20000000u, 64u), 1);
        check_int("memoryReadable null", FM_FtXh_memoryReadable(0u, 64u), 0);

        uint32_t sa = 0, sb = 0;
        FM_FtXh_cardVolumes(&sa, &sb);
        check_u32("cardVolumes A", sa, 4u);
        check_u32("cardVolumes B", sb, 4u);

        uint64_t sz = 0;
        uint8_t attrs = 0;
        check_int("cardStat", FM_FtXh_cardStat("B:\\FFDB\\XH2PAY.BIN", &sz, &attrs), FM_FTXH_OK);
        check_u32("cardStat size", (uint32_t)sz, 1234u);

        char folders[64], scratch[64];
        uint32_t flen = 0;
        check_int("cardDcimFolders", FM_FtXh_cardDcimFolders(1u, scratch, sizeof(scratch), folders, sizeof(folders), &flen),
                  FM_FTXH_OK);
        check_mem("cardDcimFolders text", folders, flen, "100_FUJI\n", 9u);

        FM_FtXhCardFile cf;
        uint8_t buf[16];
        uint32_t got = 0;
        check_int("cardReadOpen", FM_FtXh_cardReadOpen("B:\\FFDB\\XH2PAY.BIN", &cf), FM_FTXH_OK);
        check_int("cardReadSeek", FM_FtXh_cardReadSeek(&cf, 16u), FM_FTXH_OK);
        check_int("cardRead", FM_FtXh_cardRead(&cf, buf, sizeof(buf), &got), FM_FTXH_OK);
        check_u32("cardRead got", got, 16u);
        check_int("cardReadClose", FM_FtXh_cardReadClose(&cf), FM_FTXH_OK);
    }

    snprintf(mkcmd, sizeof(mkcmd), "rm -rf %s", mock.tmpdir);
    (void)system(mkcmd);

    printf(failures ? "FAILED %d\n" : "ALL PASSED\n", failures);
    return failures != 0;
}
