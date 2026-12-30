"""Check the production REC link against independently signed cleanup records."""
import ctypes as ct
import hmac
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
KEY = bytes(range(32))
PAIRING = KEY + bytes(4)
CAMERA = bytes(range(32, 64))
PHONE = bytes(range(64, 96))
BASE = 0x40000000
TOKEN = bytes(range(16))
DIGEST = bytes(range(96, 128))
COMMAND = b'\x52\x30' + TOKEN + DIGEST

# Deterministic camera challenge and a socket with no real-time waits.
FIXTURE = r'''
#include "flight.h"
#include "fm_entropy.h"
#include "socket.h"
#include "x70_timer_clock.h"
#include <string.h>

static unsigned char incoming[128];
static unsigned remaining, now, delay;
unsigned char sent[128];
unsigned sent_length, last_wait, first_wait;
int disconnected;

int FM_Entropy_fill(void *buffer, size_t length) {
    for (size_t i = 0; i < length; i++) ((unsigned char *)buffer)[i] = 32 + i;
    return 1;
}
void FM_RecFlight_stage(unsigned stage) { (void)stage; }
int FM_RecSocket_dial(const unsigned char *address, unsigned gateway) {
    (void)address; (void)gateway;
    disconnected = 0;
    return 1;
}
void FM_RecSocket_close(void) {}
unsigned FM_TimerClock_milliseconds(void) { return now; }
int FM_RecSocket_waitForInput(unsigned ms) {
    last_wait = ms;
    if (disconnected) return disconnected;
    if (!remaining || delay > ms) { now += ms; return 0; }
    now += first_wait + delay;
    first_wait = 0;
    return 1;
}
int feed(const unsigned char *p, unsigned length, unsigned delay_ms) {
    if (length > sizeof incoming) return 0;
    memcpy(incoming, p, length);
    remaining = length;
    delay = delay_ms;
    return 1;
}
int FM_RecSocket_transfer(unsigned char *p, unsigned bytes, int writing) {
    if (disconnected) return 0;
    if (writing) {
        if (bytes > sizeof sent) return 0;
        memcpy(sent, p, bytes);
        sent_length = bytes;
    } else {
        if (bytes > remaining) return 0;
        memcpy(p, incoming, bytes);
        remaining -= bytes;
        memmove(incoming, incoming + bytes, remaining);
    }
    return 1;
}
'''


@pytest.fixture(scope='module')
def link(tmp_path_factory):
    tmp = tmp_path_factory.mktemp('rec-cleanup')
    fixture = tmp / 'socket_fixture.c'
    fixture.write_text(FIXTURE)
    lib = MOD.parent / 'lib'
    includes = (MOD, *(lib / name / 'include' for name in
                       ('entropy', 'message-auth', 'hardware-trace', 'tasks', 'timer-clock')))
    openssl = Path('/opt/homebrew/opt/openssl@3')
    libraries = ('-lcrypto',)
    if openssl.is_dir():
        includes += (openssl / 'include',)
        libraries = (openssl / 'lib/libcrypto.dylib',)
    flags = ('-std=gnu99', '-fPIC', '-Wall', '-Wextra', '-Werror')
    objects = (HostObject(MOD / 'link.c', flags, includes, optional_warnings=False),
               HostObject(fixture, flags, includes, optional_warnings=False),
               HostObject(MOD / 'tests/host_auth.c', (*flags, '-DFM_Entropy_fill=host_random'),
                          includes, optional_warnings=False))
    builder = HostBuilder(MOD.parents[2], cc='cc', build_root=tmp)
    return ct.CDLL(str(builder.build_library(HostLink('rec-cleanup', objects, libraries=libraries))))


def signed(record, body):
    message = b'Fujimod REC' + CAMERA + PHONE + record.to_bytes(4, 'big') + body
    return bytes([len(body)]) + body + hmac.digest(KEY, message, 'sha256')[:16]


def sent(link):
    length = ct.c_uint.in_dll(link, 'sent_length').value
    return bytes((ct.c_ubyte * length).in_dll(link, 'sent'))


def offer(link, decision=1):
    hello = PHONE + signed(0, b'') + signed(2, bytes([32, decision]))
    assert link.feed(hello, len(hello), 0)
    name, stamp = b'DSCF0001.JPG', b'20261218T112233'
    metadata = (name + stamp + (4).to_bytes(4, 'big')).ljust(48, b'\0')
    result = ct.c_int()
    error = link.FM_RecLink_offer(PAIRING, 0, metadata, 64, bytes(16), ct.byref(result))
    fields = b'\x0a\x0c' + name + b'\x12\x0f' + stamp + b'\x18\x04\x20\x40\x2a\x10' + CAMERA[:16]
    assert sent(link) == signed(1, bytes([26, len(fields)]) + fields)
    token = ct.create_string_buffer(16)
    assert link.FM_RecLink_ticket(token) == 0 and token.raw == CAMERA[:16]
    assert not link.FM_RecLink_cleanupReady()
    assert (error, result.value) == ((10, 0) if decision == 4 else (0, decision))


def finish(link, receipt):
    assert link.feed(receipt, len(receipt), 0)
    data = ct.create_string_buffer(11)
    return link.FM_RecLink_send(ct.byref(data, 7), 4, 1, 64)


def review(link):
    offer(link)
    assert finish(link, signed(0xffffffff, b'\x20\x04')) == 0
    token = ct.create_string_buffer(16)
    assert link.FM_RecLink_ticket(token) == 1 and token.raw == CAMERA[:16]
    assert link.FM_RecLink_cleanupReady() == 1
    assert sent(link) == signed(BASE, b'\x48\x01')
    assert not link.FM_RecLink_erased(1)


def test_only_signed_final_review_opens_cleanup(link):
    review(link)
    offer(link, 4)
    offer(link, 2)
    offer(link)
    assert finish(link, signed(0xffffffff, b'\x20\x02')) == 0
    assert not link.FM_RecLink_cleanupReady()
    offer(link)
    assert finish(link, signed(2, b'\x20\x04')) != 0
    assert not link.FM_RecLink_cleanupReady()


def test_commands_and_explicit_results(link):
    review(link)
    token, digest = ct.create_string_buffer(16), ct.create_string_buffer(32)
    assert link.FM_RecLink_cleanupNext(token, digest) == 0
    assert ct.c_uint.in_dll(link, 'last_wait').value == 200
    ct.c_uint.in_dll(link, 'first_wait').value = 200
    for offset, success in ((1, 0), (3, 1)):
        command = signed(BASE + offset, COMMAND)
        assert link.feed(command, len(command), 0)
        assert link.FM_RecLink_cleanupNext(token, digest) == 1
        assert (token.raw, digest.raw) == (TOKEN, DIGEST)
        assert link.FM_RecLink_erased(success) == 1
        assert sent(link) == signed(BASE + offset + 1, bytes([88, success]))
    assert not link.FM_RecLink_cleanupReady()
    assert link.feed(command, len(command), 0)
    assert link.FM_RecLink_cleanupNext(token, digest) == -1  # replay


@pytest.mark.parametrize('readiness', [-1, 1], ids=['select-error', 'readable-eof'])
def test_disconnect_ends_cleanup(link, readiness):
    review(link)
    ct.c_int.in_dll(link, 'disconnected').value = readiness
    assert link.FM_RecLink_cleanupNext(ct.create_string_buffer(16), ct.create_string_buffer(32)) == -1
    assert not link.FM_RecLink_erased(1)


@pytest.mark.parametrize('packet,delay', [
    (signed(BASE + 1, b''), 0),
    (b'\xff', 0),
    (signed(BASE + 1, COMMAND[:-1]), 0),
    (signed(BASE + 1, COMMAND + b'\0'), 0),
    (signed(BASE + 1, b'\x52\x2f' + COMMAND[2:]), 0),
    (signed(BASE + 1, b'\x0a' + COMMAND[1:]), 0),
    (signed(BASE + 1, COMMAND)[:-1], 0),
    (signed(BASE + 1, COMMAND), 4),  # slow partial frame exceeds 200 ms
    (signed(BASE + 1, COMMAND)[:-16] + bytes(16), 0),
    (signed(BASE + 2, COMMAND), 0),
])
def test_rejected_commands_leave_outputs_untouched(link, packet, delay):
    review(link)
    token, digest = ct.create_string_buffer(16), ct.create_string_buffer(32)
    assert link.feed(packet, len(packet), delay)
    assert link.FM_RecLink_cleanupNext(token, digest) == -1
    assert (token.raw, digest.raw) == (bytes(16), bytes(32))
    assert not link.FM_RecLink_erased(1)
    assert not link.FM_RecLink_cleanupReady()
