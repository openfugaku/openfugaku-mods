#!/usr/bin/env python3
"""DriverHarness checks of the X70 network platform bindings.

The fixture links net-platform, net-worker, lifetime and libc without the
pinned NuttX sources.  The stock heap runs as firmware code; tick, calendar,
task and entropy calls are explicit driver stubs.  The fixture records DNS
server calls.
"""
from pathlib import Path
import struct
import unittest


LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]

from decomp.tools import mod  # noqa: E402
from decomp.mods.lib.tests import modtest  # noqa: E402


WORKER_CHANNEL = 0x62
WORKER_STACK = 0x6000
NUTTX_TASK_FIRST = 0x64
CLOCK_REALTIME = 0
CLOCK_MONOTONIC = 1
UNIX_FROM_1900 = 2208988800

STOCK_SECTIONS = ("section4", "overlay48", "overlay4b")
MAX_INSTRUCTIONS = 20_000_000


def split64(value):
    value &= 0xFFFFFFFFFFFFFFFF
    return value & 0xFFFFFFFF, value >> 32


def read_u32(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def read_s64(data, offset):
    return struct.unpack_from("<q", data, offset)[0]


def network_order(host_address):
    raw = struct.pack(">I", host_address)
    return struct.unpack("<I", raw)[0]


class NativeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / "tests/fixture")
        manifest = modtest.load_manifest(cls.build)
        region = manifest["regions"][0]
        cls.image = (Path(cls.build) / region["file"]).read_bytes()
        cls.base = int(region["address"], 16)
        cls.size = region["size"]
        cls.symbols = {symbol["name"]: int(symbol["address"], 16)
                       for symbol in manifest["symbols"]}
        # Static shim bodies (nuttx_task_body, terminate) have no manifest
        # entry; read their link-time addresses from the ELF symbol table.
        from elftools.elf.elffile import ELFFile
        with (Path(cls.build) / "mods.elf").open("rb") as stream:
            cls.locals = {symbol.name: symbol["st_value"]
                          for symbol in ELFFile(stream).get_section_by_name(
                              ".symtab").iter_symbols()
                          if symbol["st_shndx"] != "SHN_UNDEF"}
        cls.stock = mod.build.read_symbols("app")

    def address(self, name):
        if name in self.symbols:
            return self.symbols[name]
        if name in self.stock:
            return self.stock[name]
        raise AssertionError("unknown symbol " + name)

    def local(self, name):
        if name not in self.locals:
            raise AssertionError("unknown local symbol " + name)
        return self.locals[name]

    def make_harness(self):
        from tools.emulator.prepare.harness import FirmwareHarness
        from tools.firmware_registry import firmware_for_source

        harness = FirmwareHarness(
            firmware=firmware_for_source(__file__),
            sections=STOCK_SECTIONS,
            ram_fixture=(),
            payloads=((self.base, self.image),),
            fetch_guard=True,
            transaction_limit=1 << 20,
        )
        self.ticks = 0x1000
        self.calendar_seconds = 4000000000
        self.entropy_fail = False
        self.current_task = 0x1234
        self.task_configurations = []
        self.random_requests = []

        def get_ticks(ctx):
            ctx.write(ctx.arg(0), struct.pack("<I", self.ticks))
            return 0

        self.calendar_reads = 0

        def calendar(ctx):
            self.calendar_reads += 1
            ctx.write(ctx.arg(1), struct.pack("<I", self.calendar_seconds))
            return 0

        def current_task(ctx):
            return self.current_task

        def create_task(ctx):
            configuration = ctx.arg(0)
            data = ctx.read(configuration, 28)
            self.task_configurations.append({
                "channel": read_u32(data, 0),
                "name": read_u32(data, 4),
                "priority": read_u32(data, 8),
                "stack": read_u32(data, 12),
                "entry": read_u32(data, 16),
                "argument": read_u32(data, 20),
                "reserved": read_u32(data, 24),
            })
            return 0

        def entropy(ctx):
            length = ctx.arg(1)
            self.random_requests.append(length)
            if self.entropy_fail:
                return -1
            ctx.write(ctx.arg(0), bytes((index + 1) & 0xFF
                                        for index in range(length)))
            return 0

        harness.stub(self.address("dispatch_get_ticks"), get_ticks)
        harness.stub(self.address("calendar_read_seconds"), calendar)
        harness.stub(self.address("dispatch_current_task"), current_task)
        harness.stub(self.address("dispatch_create_task"), create_task)
        harness.stub(self.address("random_get_bytes"), entropy)
        harness.stub(self.address("lock_network_synchronization"), 0)
        harness.stub(self.address("unlock_network_synchronization"), 0)
        return harness

    def call(self, harness, target, args=()):
        if isinstance(target, str):
            target = self.address(target)
        result = harness.call(target, args,
                              max_instructions=MAX_INSTRUCTIONS)
        self.assertTrue(result["returned"], result["failure"])
        self.assertIsNone(result["failure"])
        return result

    def initialize_heap(self, harness):
        self.call(harness, "x70_network_initialize_heap")
        self.call(harness, "initialize_network_heap_memory")

    def test_tls_allocation_uses_the_stock_tcpip_heap(self):
        harness = self.make_harness()
        self.initialize_heap(harness)
        pointer = self.call(harness, "fixture_tls_alloc", (1, 64))["return_value"]
        self.assertNotEqual(pointer, 0)
        self.assertEqual(harness.read(pointer, 64), bytes(64))
        harness.write(pointer, b"x" * 64)
        self.call(harness, "fixture_tls_free", (pointer,))
        again = self.call(harness, "fixture_tls_alloc", (1, 64))["return_value"]
        self.assertNotEqual(again, 0)
        self.assertEqual(harness.read(again, 64), bytes(64))
        self.call(harness, "fixture_tls_free", (again,))

        self.assertEqual(
            self.call(harness, "fixture_tls_alloc",
                      (0x40000000, 0x40000000))["return_value"], 0)
        self.assertEqual(
            self.call(harness, "fixture_tls_alloc", (1, 0))["return_value"], 0)

    def test_borrowed_buffers_are_zero_and_go_back_to_the_heap(self):
        harness = self.make_harness()
        self.initialize_heap(harness)
        pointer = self.call(harness, "fixture_platform_alloc", (4096,))["return_value"]
        self.assertNotEqual(pointer, 0)
        self.assertEqual(pointer % 4, 0)
        self.assertEqual(harness.read(pointer, 4096), bytes(4096))
        harness.write(pointer, b"x" * 16)
        self.call(harness, "fixture_platform_free", (pointer,))
        again = self.call(harness, "fixture_platform_alloc", (4096,))["return_value"]
        self.assertNotEqual(again, 0)
        self.assertEqual(harness.read(again, 4096), bytes(4096))
        self.call(harness, "fixture_platform_free", (again,))
        self.assertEqual(
            self.call(harness, "fixture_platform_alloc", (0,))["return_value"], 0)

    def test_entropy_passes_length_and_estimate(self):
        harness = self.make_harness()
        buffer = harness.alloc(32)
        estimate = harness.alloc(4)
        self.assertEqual(
            self.call(harness, "fixture_entropy", (buffer, 32, estimate))
            ["return_value"], 0)
        self.assertEqual(harness.read(buffer, 32),
                         bytes(range(1, 33)))
        self.assertEqual(struct.unpack("<I", harness.read(estimate, 4))[0],
                         32 * 8)
        self.assertEqual(self.random_requests, [32])

        self.entropy_fail = True
        self.assertEqual(
            self.call(harness, "fixture_entropy", (buffer, 32, estimate))
            ["return_value"], 0xFFFFFFFF)
        self.assertEqual(struct.unpack("<I", harness.read(estimate, 4))[0], 0)

    def test_clock_falls_back_to_the_camera_calendar(self):
        harness = self.make_harness()
        output = harness.alloc(16)
        self.call(harness, "fixture_clock_gettime", (CLOCK_REALTIME, output))
        self.assertEqual(read_s64(harness.read(output, 8), 0),
                         self.calendar_seconds - UNIX_FROM_1900)
        self.assertEqual(read_u32(harness.read(output, 16), 8), 0)

        timer = harness.alloc(8)
        self.assertEqual(
            self.call(harness, "fixture_tls_time", (timer,))["return_value"],
            (self.calendar_seconds - UNIX_FROM_1900) & 0xFFFFFFFF)
        self.assertEqual(read_s64(harness.read(timer, 8), 0),
                         self.calendar_seconds - UNIX_FROM_1900)

    def test_time_reads_the_platform_clock(self):
        harness = self.make_harness()
        output = harness.alloc(8)
        self.assertEqual(
            self.call(harness, "fixture_time", (output,))["return_value"],
            (self.calendar_seconds - UNIX_FROM_1900) & 0xFFFFFFFF)
        self.assertEqual(read_s64(harness.read(output, 8), 0),
                         self.calendar_seconds - UNIX_FROM_1900)
        self.assertEqual(self.calendar_reads, 1)

    def test_calendar_read_is_carried_for_a_minute(self):
        harness = self.make_harness()
        output = harness.alloc(16)
        self.assertEqual(
            self.call(harness, "fixture_clock_cached", (output,))["return_value"],
            0xFFFFFFFF)
        self.assertEqual(self.calendar_reads, 0)

        self.call(harness, "fixture_clock_gettime", (CLOCK_REALTIME, output))
        self.assertEqual(self.calendar_reads, 1)
        self.ticks += 250
        self.calendar_seconds += 100
        self.call(harness, "fixture_clock_gettime", (CLOCK_REALTIME, output))
        self.assertEqual(self.calendar_reads, 1)
        self.assertEqual(read_s64(harness.read(output, 8), 0),
                         self.calendar_seconds - 100 - UNIX_FROM_1900 + 2)
        self.assertEqual(read_u32(harness.read(output, 16), 8), 500000000)
        self.assertEqual(
            self.call(harness, "fixture_clock_cached", (output,))["return_value"], 0)
        self.assertEqual(read_s64(harness.read(output, 8), 0),
                         self.calendar_seconds - 100 - UNIX_FROM_1900 + 2)
        self.assertEqual(self.calendar_reads, 1)

        self.ticks += 60 * 100
        self.call(harness, "fixture_clock_gettime", (CLOCK_REALTIME, output))
        self.assertEqual(self.calendar_reads, 2)
        self.assertEqual(read_s64(harness.read(output, 8), 0),
                         self.calendar_seconds - UNIX_FROM_1900)

    def test_ntp_clock_is_carried_by_elapsed_ticks(self):
        harness = self.make_harness()
        low, high = split64(1700000000)
        self.assertEqual(
            self.call(harness, "fixture_clock_settime",
                      (CLOCK_REALTIME, low, high, 500000000))["return_value"], 0)
        self.assertEqual(
            self.call(harness, "fixture_clock_settime",
                      (CLOCK_MONOTONIC, low, high, 0))["return_value"],
            0xFFFFFFFF)

        output = harness.alloc(16)
        self.call(harness, "fixture_clock_gettime", (CLOCK_REALTIME, output))
        self.assertEqual(read_s64(harness.read(output, 8), 0), 1700000000)
        self.assertEqual(read_u32(harness.read(output, 16), 8), 500000000)

        self.ticks += 250
        self.call(harness, "fixture_clock_gettime", (CLOCK_REALTIME, output))
        self.assertEqual(read_s64(harness.read(output, 8), 0), 1700000003)
        self.assertEqual(read_u32(harness.read(output, 16), 8), 0)

        self.call(harness, "fixture_clock_gettime", (CLOCK_MONOTONIC, output))
        self.assertEqual(read_s64(harness.read(output, 8), 0),
                         (0x1000 + 250) // 100)
        self.assertEqual(read_u32(harness.read(output, 16), 8),
                         ((0x1000 + 250) % 100) * 10000000)

        timer = harness.alloc(8)
        self.call(harness, "fixture_tls_time", (timer,))
        self.assertEqual(read_s64(harness.read(timer, 8), 0), 1700000003)

    def read_servers(self, harness):
        data = harness.read(self.address("fixture_servers"), 4 + 3 * 12)
        count = read_u32(data, 0)
        servers = [dict(family=read_u32(data, 4 + index * 12),
                        port=read_u32(data, 8 + index * 12),
                        address=read_u32(data, 12 + index * 12))
                   for index in range(count)]
        return count, servers

    def test_dns_servers_are_the_lease_then_fallback(self):
        harness = self.make_harness()
        self.assertEqual(
            self.call(harness, "fixture_dns", (0x0A000001, 0x0A000002))
            ["return_value"], 0)
        count, servers = self.read_servers(harness)
        self.assertEqual(count, 3)
        self.assertEqual([server["address"] for server in servers],
                         [network_order(0x0A000001),
                          network_order(0x0A000002),
                          network_order(0x01010101)])
        for server in servers:
            self.assertEqual(server["family"], 2)
            self.assertEqual(server["port"], 0x3500)

        self.call(harness, "fixture_dns", (0, 0))
        count, servers = self.read_servers(harness)
        self.assertEqual(count, 1)
        self.assertEqual(servers[0]["address"], network_order(0x01010101))

        self.call(harness, "fixture_dns", (0x0A000001, 0x0A000001))
        count, servers = self.read_servers(harness)
        self.assertEqual(count, 2)
        self.assertEqual([server["address"] for server in servers],
                         [network_order(0x0A000001),
                          network_order(0x01010101)])

        self.call(harness, "fixture_dns", (0x01010101, 0))
        count, servers = self.read_servers(harness)
        self.assertEqual(count, 1)
        self.assertEqual(servers[0]["address"], network_order(0x01010101))

    def test_worker_task_is_created_with_stock_services(self):
        harness = self.make_harness()
        signals = []
        harness.stub(self.address("dispatch_signal_task_or_current"),
                     lambda ctx: signals.append(ctx.arg(0)) or 0,
                     label="Declared RTOS wake for the fixture's recorded task")
        self.assertEqual(self.call(harness, "fixture_worker_start")
                         ["return_value"], 0)
        self.assertEqual(self.call(harness, "fixture_worker_start")
                         ["return_value"], 0)
        self.assertEqual(len(self.task_configurations), 1)
        task = self.task_configurations[0]
        self.assertEqual(task["channel"], WORKER_CHANNEL)
        self.assertEqual(task["priority"], 6)
        self.assertEqual(task["stack"], WORKER_STACK)
        self.assertTrue(self.base <= task["entry"] < self.base + self.size)
        self.assertEqual(task["argument"], 0)
        self.assertEqual(task["reserved"], 0)
        self.assertEqual(harness.read(task["name"], 4), b"net\x00")
        self.assertEqual(signals, [])

        counter = harness.alloc(4)
        self.assertEqual(self.call(harness, "fixture_worker_submit",
                                   (counter,))["return_value"], 0)
        self.assertEqual(signals, [WORKER_CHANNEL])
        self.assertEqual(self.call(harness, "fixture_worker_busy")
                         ["return_value"], 1)
        self.assertEqual(self.call(harness, "fixture_worker_poll")
                         ["return_value"], 1)
        self.assertEqual(harness.read(counter, 4), struct.pack("<I", 1))
        self.assertEqual(self.call(harness, "fixture_worker_last_result")
                         ["return_value"], 7)
        self.assertEqual(self.call(harness, "fixture_worker_busy")
                         ["return_value"], 0)
        self.assertEqual(self.call(harness, "fixture_worker_poll")
                         ["return_value"], 0)

        self.call(harness, "fixture_worker_submit", (counter,))
        self.call(harness, "fixture_worker_poll")
        self.assertEqual(harness.read(counter, 4), struct.pack("<I", 2))
        self.assertEqual(signals, [WORKER_CHANNEL, WORKER_CHANNEL])

    def test_nuttx_heap_and_current_task(self):
        harness = self.make_harness()
        self.initialize_heap(harness)
        pointer = self.call(harness, "fixture_malloc", (32,))["return_value"]
        self.assertNotEqual(pointer, 0)
        self.call(harness, "fixture_free", (pointer,))
        self.assertEqual(self.call(harness, "fixture_current_task")
                         ["return_value"], 0x1234)

    def test_nuttx_task_create_inserts_the_task_name(self):
        harness = self.make_harness()
        self.initialize_heap(harness)
        name = harness.alloc(8)
        harness.write(name, b"ntp\x00")
        server = harness.alloc(16)
        harness.write(server, b"ntp.test\x00")
        pid = self.call(harness, "fixture_task_create",
                        (name, 90, 2048, server))["return_value"]
        self.assertEqual(pid, NUTTX_TASK_FIRST)
        self.assertEqual(len(self.task_configurations), 1)
        task = self.task_configurations[0]
        self.assertEqual(task["channel"], NUTTX_TASK_FIRST)
        self.assertEqual(task["priority"], 5)
        self.assertEqual(task["stack"], 2048)
        self.assertTrue(self.base <= task["entry"] < self.base + self.size)
        self.assertNotEqual(task["argument"], 0)

        context = task["argument"]
        self.assertEqual(read_u32(harness.read(context + 20, 4), 0), 1)
        argv = read_u32(harness.read(context + 24, 4), 0)
        first = read_u32(harness.read(argv, 4), 0)
        second = read_u32(harness.read(argv + 4, 4), 0)
        self.assertEqual(harness.read(first, 4), b"ntp\x00")
        self.assertEqual(harness.read(second, 9), b"ntp.test\x00")
        self.assertEqual(self.call(harness, "fixture_nuttx_last")
                         ["return_value"], 0)

    def test_nuttx_task_runs_the_linked_shim_body(self):
        harness = self.make_harness()
        self.initialize_heap(harness)
        name = harness.alloc(8)
        harness.write(name, b"ntp\x00")
        server = harness.alloc(16)
        harness.write(server, b"ntp.test\x00")
        self.assertEqual(self.call(harness, "fixture_task_create",
                                   (name, 90, 2048, server))["return_value"],
                         NUTTX_TASK_FIRST)
        task = self.task_configurations[0]

        # The stock dispatcher runs the recorded entry and TEARDOWN runs the
        # recorded delete. Both must be the shim's linked body and terminate,
        # not a caller entry that merely lies somewhere inside the image.
        self.assertEqual(task["entry"], self.local("nuttx_task_body"))
        self.assertEqual(read_u32(harness.read(task["argument"] + 12, 4), 0),
                         self.local("terminate"))

        # Running the recorded entry the way the dispatcher does reaches the
        # NuttX entry with the task's argument vector. The body parks forever
        # after that one dispatch (freeing the vector first), so read the
        # vector now and stop the call at the body's first park.
        argv = read_u32(harness.read(task["argument"] + 24, 4), 0)
        harness.stop_at(self.address("x70_task_wait"))
        result = harness.call(task["entry"], (task["argument"],),
                              max_instructions=200_000)
        self.assertFalse(result["returned"], result)
        self.assertIsNone(result["failure"])
        self.assertEqual(result["stopped_at"], self.address("x70_task_wait"))
        self.assertEqual(self.call(harness, "fixture_nuttx_argv")
                         ["return_value"], argv)

    def test_nuttx_priorities_map_into_the_dispatch_range(self):
        harness = self.make_harness()
        self.initialize_heap(harness)
        name = harness.alloc(8)
        harness.write(name, b"ntp\x00")
        server = harness.alloc(16)
        harness.write(server, b"ntp.test\x00")

        self.assertEqual(self.call(harness, "fixture_task_create",
                                   (name, 1, 2048, server))["return_value"],
                         NUTTX_TASK_FIRST)
        self.assertEqual(self.call(harness, "fixture_task_create",
                                   (name, 255, 2048, server))["return_value"],
                         NUTTX_TASK_FIRST + 1)
        self.assertEqual([task["priority"] for task in self.task_configurations],
                         [1, 15])


if __name__ == "__main__":
    unittest.main()
