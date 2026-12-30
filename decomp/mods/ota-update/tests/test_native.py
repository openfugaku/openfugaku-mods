#!/usr/bin/env python3
"""DriverHarness checks of the camera clock, delay and power-off hold."""
from pathlib import Path
import struct
import unittest

MOD = Path(__file__).resolve().parents[1]
FIXTURE = MOD / "tests/native"
ROOT = MOD.parents[2]
from decomp.mods.lib.tests import modtest  # noqa: E402
from decomp.tools import mod  # noqa: E402


class NativePlatform(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        modtest.require_toolchain()
        cls.build = modtest.runtime(FIXTURE)
        cls.manifest = modtest.load_manifest(cls.build)
        region = cls.manifest["regions"][0]
        cls.region = (Path(cls.build) / region["file"]).read_bytes()
        cls.base = int(region["address"], 16)
        cls.symbols = {item["name"]: int(item["address"], 16)
                       for item in cls.manifest["symbols"]}
        cls.stock = mod.build.read_symbols("app")

    def addr(self, name):
        if name in self.symbols:
            return self.symbols[name]
        if name in self.stock:
            return self.stock[name]
        raise AssertionError("unknown symbol " + name)

    def make_harness(self):
        from tools.emulator.prepare.harness import FirmwareHarness
        from tools.firmware_registry import firmware_for_source

        harness = FirmwareHarness(
            firmware=firmware_for_source(__file__),
            sections=("section4", "section5", "overlay48", "overlay4b"),
            ram_fixture=(),
            payloads=((self.base, self.region),), fetch_guard=True,
            transaction_limit=1 << 20)
        self.cancels = 0
        self.restarts = 0
        self.starts = []
        self.stops = []
        self.delays = 0

        def cancel(ctx):
            del ctx
            self.cancels += 1
            return 0

        def restart(ctx):
            del ctx
            self.restarts += 1
            return 0

        def start_timer(ctx):
            self.starts.append((ctx.arg(0), ctx.arg(1), ctx.arg(2),
                                ctx.arg(3)))
            ctx.write(ctx.arg(3), struct.pack("<I", 0x1234))
            return 0

        def stop_timer(ctx):
            self.stops.append(ctx.arg(0))
            return 0

        def ticks(ctx):
            ctx.write(ctx.arg(0), struct.pack("<i", 123))
            return 0

        def delay(ctx):
            del ctx
            self.delays += 1
            return 0

        harness.stub(self.addr("ui_cancel_timer3"), cancel,
                     label="record auto-power-off cancellation")
        harness.stub(self.addr("ui_restart_timer3_from_settings"), restart,
                     label="record stock auto-power-off restore")
        harness.stub(self.addr("ui_sys_start_timer"), start_timer,
                     label="record the one-second hold timer")
        harness.stub(self.addr("ui_sys_stop_timer"), stop_timer,
                     label="record hold timer cancellation")
        harness.stub(self.addr("dispatch_get_ticks"), ticks,
                     label="fixed ten-millisecond tick source")
        harness.stub(self.addr("dispatch_delay_ticks"), delay,
                     label="record worker delay")
        return harness

    def call(self, harness, name, args=()):
        result = harness.call(self.addr(name), args, max_instructions=20000)
        self.assertTrue(result["returned"], result)
        self.assertIsNone(result["failure"], result)
        return result["return_value"]

    def test_exports_and_libraries(self):
        for name in ("x70_ota_update_power_hold",
                     "x70_ota_update_power_release", "x70_ota_update_now_ms",
                     "x70_ota_update_delay"):
            with self.subTest(name=name):
                self.assertIn(name, self.symbols)
        libraries = {item["name"] for item in self.manifest["libs"]}
        for name in ("lifetime", "libc"):
            with self.subTest(library=name):
                self.assertIn(name, libraries)
        self.assertIn("ota-update-native", [item["name"] for item in self.manifest["mods"]])

    def test_clock_delay_and_power_hold(self):
        harness = self.make_harness()
        self.assertEqual(self.call(harness, "x70_ota_update_now_ms"), 1230)
        self.call(harness, "x70_ota_update_delay")
        self.assertEqual(self.delays, 1)

        self.assertEqual(self.call(harness, "x70_ota_update_power_hold"), 0)
        self.assertEqual(self.cancels, 1)
        self.assertEqual(len(self.starts), 1)
        timer_id, milliseconds, callback, handle = self.starts[0]
        self.assertEqual((timer_id, milliseconds), (0, 1000))
        self.assertNotEqual(callback, 0)
        self.assertNotEqual(handle, 0)

        self.assertEqual(self.call(harness, "x70_ota_update_power_hold"), 0)
        self.assertEqual(self.cancels, 1)
        self.assertEqual(len(self.starts), 1)

        self.call(harness, "x70_ota_update_power_release")
        self.assertEqual(self.stops, [0x1234])
        self.assertEqual(self.restarts, 1)
        self.call(harness, "x70_ota_update_power_release")
        self.assertEqual(self.stops, [0x1234])
        self.assertEqual(self.restarts, 1)

if __name__ == "__main__":
    unittest.main()
