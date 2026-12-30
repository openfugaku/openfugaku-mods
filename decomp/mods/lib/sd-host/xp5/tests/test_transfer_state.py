"""Native C checks of bounded CMD13 completion; no target execution."""
from pathlib import Path
import subprocess
import tempfile
import sys
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[6]
LIB = Path(__file__).resolve().parents[1]
PROTOCOL = ROOT / 'decomp/mods/lib/sd-protocol/include'
WORD = ROOT / 'decomp/mods/lib/word-access'
COMPILE_FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror")


class TransferState(unittest.TestCase):
    def test_ocr_exhaustion_classifies_all_returned_words(self):
        output = ROOT / 'out'
        output.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='sd-ocr-', dir=output) as directory:
            root = Path(directory)
            source = root / 'check.c'
            source.write_text(r'''
#include <assert.h>
#include "sd_card.h"
#include "sd_pio.h"
static unsigned scenario, probe_done, attempts, delays;
int sd_host_reset_lines(uintptr_t base, sd_wait_fn wait, void *context) {
    (void)base; (void)wait; (void)context;
    assert(0 && "CMD8 must take the v2 path");
    return SD_HOST_OK;
}
int sd_command(uintptr_t base, uint32_t request, uint32_t arg, uint32_t *r,
               uint32_t words, uint32_t limit, uint16_t *error,
               struct sd_command_observation *observation) {
    (void)error;
    assert(base == 1 && limit == 77);
    if (request == 0x00000000) { assert(arg == 0 && words == 0); return 0; }
    if (request == 0x081a0000) {
        assert(arg == 0x1aa && words == 1);
        r[0] = 0x1aa;
        return 0;
    }
    if (request == 0x371a0000) {
        assert(arg == 0 && words == 1);
        r[0] = probe_done ? 0x00000120 : 0;
        return 0;
    }
    assert(request == 0x29020000 && words == 1);
    if (!probe_done) {
        assert(arg == 0);
        probe_done = 1;
        r[0] = 0x00ff8000;
    } else {
        assert(arg == 0x40ff8000);
        ++attempts;
        r[0] = scenario == 0 ? 0 : 0x00ff8000;
        if (scenario == 2 && attempts == 151) r[0] = 0x00ff8001;
        if (observation != 0)
        {
            observation->normal_status = attempts == 300 ? 0x0201 : 0x0001;
            observation->response_before_ack = attempts == 1 ? 0xdeadbeef :
                                               attempts == 300 ? 0xcafebabe : 0;
            observation->present_state = attempts == 1 ? 0x10000 :
                                         attempts == 300 ? 0x20000 : 0;
        }
    }
    return 0;
}
static void delay(void *context, uint32_t ticks) {
    assert(context == 0 && ticks == 10);
    ++delays;
}
int main(void) {
    for (scenario = 0; scenario < 3; ++scenario) {
        struct sd_card card = {0};
        struct sd_card_ocr_trace trace = {0};
        uint32_t stage = 0;
        probe_done = attempts = delays = 0;
        assert(sd_card_initialize(1, 77, delay, 0, &card, &stage, &trace) == SD_PIO_TIMEOUT);
        assert(probe_done == 1 && attempts == 300 && delays == 299);
        assert(stage == 14 + scenario);
        assert(trace.probe_ocr == 0x00ff8000 && trace.retry_argument == 0x40ff8000);
        assert(trace.first_ocr == (scenario == 0 ? 0 : 0x00ff8000));
        assert(trace.last_ocr == trace.first_ocr);
        assert(trace.first_normal_status == 1 && trace.last_normal_status == 0x0201);
        assert(trace.first_ocr_before_ack == 0xdeadbeef);
        assert(trace.last_ocr_before_ack == 0xcafebabe);
        assert(trace.first_cmd55 == 0x120 && trace.last_cmd55 == 0x120);
        assert(trace.first_present_state == 0x10000);
        assert(trace.last_present_state == 0x20000);
    }
}
''')
            subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-ffunction-sections', '-fdata-sections',
                            '-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections',
                            '-I', str(LIB / 'include'), '-I', str(PROTOCOL), str(source), str(LIB / 'sd_card.c'),
                            '-o', str(root / 'check')], check=True)
            subprocess.run([str(root / 'check')], check=True)

    def test_cmd13_bound_and_errors(self):
        output = ROOT / 'out'
        output.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='sd-transfer-', dir=output) as directory:
            root = Path(directory)
            source = root / 'check.c'
            source.write_text(r'''
#include <assert.h>
#include "sd_card.h"
#include "sd_pio.h"
static unsigned calls, delays, mode;
int sd_command(uintptr_t base, uint32_t request, uint32_t arg, uint32_t *r,
               uint32_t words, uint32_t limit, uint16_t *error,
               struct sd_command_observation *observation) {
    (void)error;
    (void)observation;
    assert(base == 1 && request == 0x0d1a0000 && arg == 0x12340000);
    assert(words == 1 && limit == 77);
    ++calls;
    r[0] = mode == 2 ? (1u << 22) : ((mode == 1 || calls < 3 ? 7u : 4u) << 9) | 256;
    return mode == 3 ? SD_PIO_CONTROLLER_ERROR : 0;
}
static void delay(void *ctx, uint32_t ticks) { assert(!ctx && ticks == 1); ++delays; }
int main(void) {
    struct sd_card card = {.rca = 0x1234};
    assert(sd_card_wait_transfer_state(1, &card, 77, 5, delay, 0) == 0);
    assert(calls == 3 && delays == 2);
    calls = delays = 0; mode = 1;
    assert(sd_card_wait_transfer_state(1, &card, 77, 5, delay, 0) == SD_PIO_TIMEOUT);
    assert(calls == 5 && delays == 4);
    mode = 2;
    assert(sd_card_wait_transfer_state(1, &card, 77, 5, delay, 0) == SD_PIO_CARD_ERROR);
    mode = 3;
    assert(sd_card_wait_transfer_state(1, &card, 77, 5, delay, 0) == SD_PIO_CONTROLLER_ERROR);
    assert(sd_card_wait_transfer_state(1, &card, 77, 0, delay, 0) == SD_PIO_INVALID_ARGUMENT);
}
''')
            # Unused card-setup and PIO wrappers are discarded by the native linker.
            includes = ((LIB / 'include').relative_to(ROOT), PROTOCOL.relative_to(ROOT),
                        (WORD / 'include').relative_to(ROOT))
            compile_flags = (*COMPILE_FLAGS, '-ffunction-sections', '-fdata-sections')
            objects = tuple(
                HostObject(path.relative_to(ROOT), compile_flags, includes,
                           optional_warnings=False)
                for path in (source, LIB / 'sd_card.c', WORD / 'word_access.c')
            )
            link_flags = ('-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections',)
            executable = HostBuilder(ROOT, cc='cc').build_check(
                HostLink('sd-card-transfer-state', objects, flags=link_flags)
            )
            subprocess.run([str(executable)], check=True)

    def test_cmd55_previous_command_bits_and_cmd8_resend(self):
        """CMD55 tolerates bits about the previous command; a CRC-dropped
        CMD8 is resent once (X-H2S 7.30 SD startup)."""
        output = ROOT / 'out'
        output.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='sd-cmd55-', dir=output) as directory:
            root = Path(directory)
            source = root / 'check.c'
            source.write_text(r"""
#include <assert.h>
#include "sd_card.h"
#include "sd_host.h"
#include "sd_pio.h"
#define CMD8 0x081a0000u
#define CMD55 0x371a0000u
#define ACMD41 0x29020000u
#define CMD2 0x02090000u
static unsigned mode, cmd8s, cmd55s, resets, last_acmd41;
int sd_command(uintptr_t base, uint32_t request, uint32_t arg, uint32_t *r,
               uint32_t words, uint32_t limit, uint16_t *error,
               struct sd_command_observation *observation) {
    (void)base; (void)words; (void)limit; (void)error; (void)observation;
    if (request == CMD8) { ++cmd8s; r[0] = 0x1aa; return 0; }
    if (request == CMD55) {
        ++cmd55s;
        if (cmd55s == 1)
            r[0] = mode == 0 ? (1u << 23) | 0x120 :
                   mode == 1 ? (1u << 22) | 0x120 : (1u << 19) | 0x120;
        else r[0] = 0x120;
        return 0;
    }
    if (request == ACMD41) {
        last_acmd41 = arg;
        r[0] = cmd55s >= 3 ? 0xc0ff8000u : 0x00ff8000u;
        return 0;
    }
    if (request == CMD2) return SD_PIO_CONTROLLER_ERROR;
    r[0] = 0;
    return 0;
}
int sd_host_reset_lines(uintptr_t base, sd_wait_fn delay, void *ctx) {
    (void)base; (void)delay; (void)ctx; ++resets; return SD_HOST_OK;
}
static void delay(void *ctx, uint32_t ticks) { (void)ctx; (void)ticks; }
static int run(unsigned m) {
    struct sd_card card = {0};
    mode = m; cmd8s = cmd55s = resets = last_acmd41 = 0;
    return sd_card_initialize(1, 77, delay, 0, &card, 0, 0);
}
int main(void) {
    /* COM_CRC_ERROR on the probe CMD55: CMD8 once more, then continue. */
    assert(run(0) == SD_PIO_CONTROLLER_ERROR);  /* stopped at CMD2 */
    assert(cmd8s == 2 && resets == 0);
    assert((last_acmd41 & 0x40000000u) != 0);  /* still SD v2 */
    /* ILLEGAL_COMMAND alone reports the previous command: no failure. */
    assert(run(1) == SD_PIO_CONTROLLER_ERROR);
    assert(cmd8s == 1);
    /* Any other R1 error still fails the probe. */
    assert(run(2) == SD_PIO_CARD_ERROR);
    assert(cmd8s == 1 && cmd55s == 1);
}
""")
            includes = ((LIB / 'include').relative_to(ROOT), PROTOCOL.relative_to(ROOT),
                        (WORD / 'include').relative_to(ROOT))
            compile_flags = (*COMPILE_FLAGS, '-ffunction-sections', '-fdata-sections')
            objects = tuple(
                HostObject(path.relative_to(ROOT), compile_flags, includes,
                           optional_warnings=False)
                for path in (source, LIB / 'sd_card.c', WORD / 'word_access.c')
            )
            link_flags = ('-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections',)
            executable = HostBuilder(ROOT, cc='cc').build_check(
                HostLink('sd-card-cmd55', objects, flags=link_flags)
            )
            subprocess.run([str(executable)], check=True)

    def test_command_acknowledges_only_command_complete(self):
        output = ROOT / 'out'
        output.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='sd-command-', dir=output) as directory:
            root = Path(directory)
            source = root / 'check.c'
            source.write_text(r'''
#include <assert.h>
#include "sd_pio.c"
int main(void) {
    uint32_t registers[128] = {0};
    uintptr_t base = (uintptr_t)registers;
    uint32_t response = 0;
    *reg16(base, SDHCI_NORMAL_STATUS) = STATUS_COMMAND_COMPLETE | STATUS_TRANSFER_COMPLETE;
    *reg32(base, SDHCI_RESPONSE0) = 0x12345678;
    *reg32(base, SDHCI_PRESENT_STATE) = 0x12340000;
    struct sd_command_observation observation = {0};
    assert(poll_interrupt(base, STATUS_COMMAND_COMPLETE, 1, &response, 0, &observation) == 0);
    assert(*reg16(base, SDHCI_NORMAL_STATUS) == STATUS_COMMAND_COMPLETE);
    assert(response == 0x12345678);
    assert(observation.normal_status == (STATUS_COMMAND_COMPLETE | STATUS_TRANSFER_COMPLETE));
    assert(observation.response_before_ack == 0x12345678);
    assert(observation.present_state == 0x12340000);
}
''')
            includes = (LIB.relative_to(ROOT), (LIB / 'include').relative_to(ROOT), PROTOCOL.relative_to(ROOT),
                        (WORD / 'include').relative_to(ROOT))
            objects = (HostObject(source.relative_to(ROOT), COMPILE_FLAGS, includes,
                                  optional_warnings=False),
                       HostObject(WORD / 'word_access.c', COMPILE_FLAGS,
                                  ((WORD / 'include').relative_to(ROOT),),
                                  optional_warnings=False))
            executable = HostBuilder(ROOT, cc='cc').build_check(
                HostLink('sd-command-complete', objects)
            )
            subprocess.run([str(executable)], check=True)
