"""Host FatFs tests for opt-in exFAT support and refusal cases.

Generates exFAT, FAT32, FAT16, and non-FAT virtual block devices directly in
Python without privileged mounts or large temporary files. Large (>1 GiB)
files use deterministic computed sectors verified byte-for-byte in C.
"""
from __future__ import annotations

import math
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[5]
COMPONENT = Path(__file__).resolve().parents[1]

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

XFVS_MAGIC = 0x53564658
SECTOR_SIZE = 512

# FatFs FRESULT values (decomp/mods/lib/fatfs/upstream/ff.h:293-314).
FR_OK = 0
FR_DISK_ERR = 1
FR_INT_ERR = 2
FR_NO_FILE = 4
FR_NO_FILESYSTEM = 13

COMMON_FLAGS = (
    "-std=c11",
    "-Wall",
    "-Wextra",
    "-Werror",
    "-Wno-misleading-indentation",
    "-Wno-unused-function",
    "-O2",
    "-DX70_FATFS_BOOT",
)


def _compiler() -> str:
    return os.environ.get("CC") or "cc"


def _build_driver(name: str, *, exfat: bool) -> Path:
    includes = (
        (COMPONENT / "include").relative_to(ROOT),
        (COMPONENT / "private").relative_to(ROOT),
    )
    flags = COMMON_FLAGS + (("-DX70_FATFS_EXFAT",) if exfat else ())
    sources = [
        COMPONENT / "upstream/ff.c",
        COMPONENT / "diskio.c",
        COMPONENT / "fatfs.c",
        COMPONENT / "tests/exfat_host.c",
    ]
    if exfat:
        sources.insert(1, COMPONENT / "upstream/ffunicode.c")
    objects = tuple(
        HostObject(src.relative_to(ROOT), flags, includes, optional_warnings=False)
        for src in sources
    )
    return HostBuilder(ROOT, cc=_compiler()).build_check(HostLink(name, objects))


def _pattern_bytes(length: int, seed: int, offset: int = 0) -> bytes:
    """Match pattern_word() in exfat_host.c for small files."""
    out = bytearray(length)
    for i in range(length):
        pos = offset + i
        word = (((pos >> 2) * 2654435761) & 0xFFFFFFFF) ^ (seed & 0xFFFFFFFF)
        out[i] = (word >> ((pos & 3) * 8)) & 0xFF
    return bytes(out)


def _write_virtual_disk(
    path: Path,
    total_sectors: int,
    explicit_sectors: dict[int, bytes | bytearray],
    runs: list[tuple[int, int, int, int]] = (),
    *,
    fail_lba: int = 0xFFFFFFFF,
) -> None:
    items = sorted(explicit_sectors.items())
    with path.open("wb") as stream:
        stream.write(
            struct.pack(
                "<6I",
                XFVS_MAGIC,
                total_sectors,
                len(items),
                len(runs),
                fail_lba,
                0,
            )
        )
        for lba, data in items:
            assert len(data) == SECTOR_SIZE, f"sector {lba} has length {len(data)}"
            stream.write(struct.pack("<I", lba))
            stream.write(data)
        for start_lba, sector_count, logical_offset, seed in runs:
            stream.write(
                struct.pack(
                    "<IIQII", start_lba, sector_count, logical_offset, seed, 0
                )
            )


def _mbr(partition_type: int, start_lba: int, sector_count: int) -> bytearray:
    sector = bytearray(SECTOR_SIZE)
    struct.pack_into(
        "<BBBBBBBBII",
        sector,
        0x1BE,
        0x00,
        0x00,
        0x02,
        0x00,
        partition_type,
        0xFE,
        0xFF,
        0xFF,
        start_lba,
        sector_count,
    )
    sector[0x1FE] = 0x55
    sector[0x1FF] = 0xAA
    return sector


def _exfat_boot_checksum(sectors_0_to_10: bytes) -> int:
    assert len(sectors_0_to_10) == 11 * SECTOR_SIZE
    checksum = 0
    for idx, byte in enumerate(sectors_0_to_10):
        if idx in (106, 107, 112):
            continue
        checksum = (((checksum & 1) << 31) | (checksum >> 1)) + byte
        checksum &= 0xFFFFFFFF
    return checksum


def _exfat_name_hash(name: str) -> int:
    checksum = 0
    for ch in name.upper():
        code = ord(ch)
        for byte in (code & 0xFF, (code >> 8) & 0xFF):
            checksum = (((checksum & 1) << 15) | (checksum >> 1)) + byte
            checksum &= 0xFFFF
    return checksum


def _exfat_entry_set_checksum(entry_set: bytes) -> int:
    checksum = 0
    for idx, byte in enumerate(entry_set):
        if idx in (2, 3):
            continue
        checksum = (((checksum & 1) << 15) | (checksum >> 1)) + byte
        checksum &= 0xFFFF
    return checksum


def _exfat_file_entry_set(
    name: str,
    first_cluster: int,
    data_length: int,
    *,
    no_fat_chain: bool,
    attributes: int = 0x20,
    corrupt_checksum: bool = False,
) -> bytes:
    utf16 = name.encode("utf-16-le")
    char_count = len(utf16) // 2
    name_entries = math.ceil(char_count / 15)
    secondary_count = 1 + name_entries
    buf = bytearray((1 + secondary_count) * 32)
    # 0x85 File Directory Entry
    buf[0] = 0x85
    buf[1] = secondary_count
    struct.pack_into("<H", buf, 4, attributes)
    # 0xC0 Stream Extension Entry
    buf[32] = 0xC0
    buf[33] = 0x03 if no_fat_chain else 0x01
    buf[35] = char_count
    struct.pack_into("<H", buf, 36, _exfat_name_hash(name))
    struct.pack_into("<Q", buf, 40, data_length)
    struct.pack_into("<I", buf, 52, first_cluster)
    struct.pack_into("<Q", buf, 56, data_length)
    # 0xC1 File Name Entries
    for idx in range(name_entries):
        base = (2 + idx) * 32
        buf[base] = 0xC1
        buf[base + 1] = 0x00
        chunk = utf16[idx * 30 : (idx + 1) * 30]
        buf[base + 2 : base + 2 + len(chunk)] = chunk
    checksum = _exfat_entry_set_checksum(bytes(buf))
    if corrupt_checksum:
        checksum ^= 0xFFFF
    struct.pack_into("<H", buf, 2, checksum)
    return bytes(buf)


def _exfat_bitmap_entry(first_cluster: int, data_length: int) -> bytes:
    entry = bytearray(32)
    entry[0] = 0x81
    struct.pack_into("<I", entry, 20, first_cluster)
    struct.pack_into("<Q", entry, 24, data_length)
    return bytes(entry)


def _exfat_upcase_entry(first_cluster: int, data_length: int, checksum: int = 0) -> bytes:
    entry = bytearray(32)
    entry[0] = 0x82
    struct.pack_into("<I", entry, 4, checksum)
    struct.pack_into("<I", entry, 20, first_cluster)
    struct.pack_into("<Q", entry, 24, data_length)
    return bytes(entry)


def _exfat_volume_label_entry(label: str) -> bytes:
    entry = bytearray(32)
    entry[0] = 0x83
    utf16 = label.encode("utf-16-le")
    entry[1] = len(utf16) // 2
    entry[2 : 2 + len(utf16)] = utf16
    return bytes(entry)


def _exfat_deleted_entry_set(name: str) -> bytes:
    raw = bytearray(_exfat_file_entry_set(name, 2, 16, no_fat_chain=True))
    for off in range(0, len(raw), 32):
        raw[off] &= 0x7F
    return bytes(raw)


def _build_exfat_volume(
    path: Path,
    *,
    partition_start: int = 2048,
    use_mbr: bool = True,
    mbr_type: int = 0x07,
    sectors_per_cluster_shift: int = 3,
    bytes_per_sector_shift: int = 9,
    cluster_count: int = 4096,
    fat_offset: int = 24,
    num_fats: int = 1,
    fs_revision: int = 0x0100,
    bitmap_cluster: int = 2,
    upcase_cluster: int = 3,
    root_cluster: int = 4,
    root_cluster_chain: list[int] | None = None,
    bitmap_chain: list[int] | None = None,
    include_bitmap_entry: bool = True,
    root_entries: list[bytes] = (),
    fat_links: dict[int, int] | None = None,
    explicit_cluster_data: dict[int, bytes] | None = None,
    computed_cluster_runs: list[tuple[int, int, int, int]] = (),
    volume_length_override: int | None = None,
    disk_sectors_override: int | None = None,
    fail_lba: int = 0xFFFFFFFF,
) -> dict[str, int]:
    """Build a minimal, spec-valid (or intentionally mutated) virtual exFAT volume."""
    spc = 1 << sectors_per_cluster_shift
    cluster_bytes = spc * SECTOR_SIZE
    fat_length = max(1, math.ceil((cluster_count + 2) * 4 / SECTOR_SIZE))
    cluster_heap_offset = fat_offset + fat_length * num_fats
    volume_length = (
        volume_length_override
        if volume_length_override is not None
        else cluster_heap_offset + cluster_count * spc
    )
    total_sectors = (
        disk_sectors_override
        if disk_sectors_override is not None
        else partition_start + volume_length
    )

    sectors: dict[int, bytearray] = {}

    if use_mbr:
        mbr_count = min(volume_length, 0xFFFFFFFF - partition_start)
        sectors[0] = _mbr(mbr_type, partition_start, mbr_count)

    # Primary boot region (sectors 0..11 relative to partition_start).
    boot = bytearray(11 * SECTOR_SIZE)
    boot[0:3] = b"\xEB\x76\x90"
    boot[3:11] = b"EXFAT   "
    struct.pack_into("<Q", boot, 0x40, partition_start)
    struct.pack_into("<Q", boot, 0x48, volume_length)
    struct.pack_into("<I", boot, 0x50, fat_offset)
    struct.pack_into("<I", boot, 0x54, fat_length)
    struct.pack_into("<I", boot, 0x58, cluster_heap_offset)
    struct.pack_into("<I", boot, 0x5C, cluster_count)
    struct.pack_into("<I", boot, 0x60, root_cluster)
    struct.pack_into("<I", boot, 0x64, 0x20261127)
    struct.pack_into("<H", boot, 0x68, fs_revision)
    struct.pack_into("<H", boot, 0x6A, 0)
    boot[0x6C] = bytes_per_sector_shift
    boot[0x6D] = sectors_per_cluster_shift
    boot[0x6E] = num_fats
    boot[0x6F] = 0x80
    boot[0x70] = 0xFF
    boot[0x1FE] = 0x55
    boot[0x1FF] = 0xAA
    for ext in range(1, 9):
        boot[ext * SECTOR_SIZE + 0x1FE] = 0x55
        boot[ext * SECTOR_SIZE + 0x1FF] = 0xAA
    checksum = _exfat_boot_checksum(bytes(boot))
    checksum_sector = bytearray(struct.pack("<I", checksum) * 128)

    for rel in range(11):
        sec = bytearray(boot[rel * SECTOR_SIZE : (rel + 1) * SECTOR_SIZE])
        sectors[partition_start + rel] = sec
        sectors[partition_start + 12 + rel] = bytearray(sec)
    sectors[partition_start + 11] = checksum_sector
    sectors[partition_start + 23] = bytearray(checksum_sector)

    # FAT entries.
    fat_entries: dict[int, int] = {0: 0xFFFFFFF8, 1: 0xFFFFFFFF}
    bm_clusters = bitmap_chain if bitmap_chain is not None else [bitmap_cluster]
    for idx, cl in enumerate(bm_clusters):
        fat_entries[cl] = bm_clusters[idx + 1] if idx + 1 < len(bm_clusters) else 0xFFFFFFFF
    fat_entries[upcase_cluster] = 0xFFFFFFFF
    rt_clusters = root_cluster_chain if root_cluster_chain is not None else [root_cluster]
    for idx, cl in enumerate(rt_clusters):
        fat_entries[cl] = rt_clusters[idx + 1] if idx + 1 < len(rt_clusters) else 0xFFFFFFFF
    if fat_links:
        fat_entries.update(fat_links)

    fat_base = partition_start + fat_offset
    for cl, val in fat_entries.items():
        fat_sec_idx = cl // 128
        fat_off = (cl % 128) * 4
        lba = fat_base + fat_sec_idx
        sec = sectors.setdefault(lba, bytearray(SECTOR_SIZE))
        struct.pack_into("<I", sec, fat_off, val & 0xFFFFFFFF)

    def cluster_lba(cl: int) -> int:
        return partition_start + cluster_heap_offset + (cl - 2) * spc

    # Root directory contents across rt_clusters.
    root_blob = bytearray()
    if include_bitmap_entry:
        bitmap_bytes = max(1, math.ceil(cluster_count / 8))
        root_blob.extend(_exfat_bitmap_entry(bm_clusters[0], bitmap_bytes))
    root_blob.extend(_exfat_upcase_entry(upcase_cluster, 512))
    for entry in root_entries:
        root_blob.extend(entry)
    assert len(root_blob) <= len(rt_clusters) * cluster_bytes, "root dir overflow"
    for idx, cl in enumerate(rt_clusters):
        chunk = root_blob[idx * cluster_bytes : (idx + 1) * cluster_bytes]
        for s_off in range(0, len(chunk), SECTOR_SIZE):
            part = chunk[s_off : s_off + SECTOR_SIZE]
            sec = bytearray(SECTOR_SIZE)
            sec[: len(part)] = part
            sectors[cluster_lba(cl) + s_off // SECTOR_SIZE] = sec

    # Explicit file data clusters.
    for cl, data in (explicit_cluster_data or {}).items():
        assert len(data) <= cluster_bytes
        for s_off in range(0, len(data), SECTOR_SIZE):
            part = data[s_off : s_off + SECTOR_SIZE]
            sec = bytearray(SECTOR_SIZE)
            sec[: len(part)] = part
            sectors[cluster_lba(cl) + s_off // SECTOR_SIZE] = sec

    runs = [
        (cluster_lba(start_cl), cl_count * spc, logical_offset, seed)
        for start_cl, cl_count, logical_offset, seed in computed_cluster_runs
    ]
    _write_virtual_disk(path, total_sectors, sectors, runs, fail_lba=fail_lba)
    return {
        "partition_start": partition_start,
        "fat_base": fat_base,
        "data_base": partition_start + cluster_heap_offset,
        "spc": spc,
        "root_lba": cluster_lba(root_cluster),
    }


def _build_fat32_or_fat16_volume(
    path: Path,
    *,
    fat32: bool,
    file_name_83: bytes = b"FFBOOT  BIN",
    file_data: bytes = b"",
    partition_start: int = 2048,
) -> None:
    """Build a minimal FAT32 or FAT16 virtual volume with one root file."""
    sectors: dict[int, bytearray] = {}
    spc = 8  # 4 KiB clusters
    reserved = 32 if fat32 else 1
    num_fats = 2
    if fat32:
        clusters = 66000  # > 65525 required for FAT32
        fat_sectors = math.ceil((clusters + 2) * 4 / SECTOR_SIZE)
        root_ent_cnt = 0
        root_dir_sectors = 0
        mbr_type = 0x0C
    else:
        clusters = 5000  # 4086..65525 -> FAT16
        fat_sectors = math.ceil((clusters + 2) * 2 / SECTOR_SIZE)
        root_ent_cnt = 512
        root_dir_sectors = (root_ent_cnt * 32) // SECTOR_SIZE
        mbr_type = 0x06

    data_offset = reserved + num_fats * fat_sectors + root_dir_sectors
    volume_sectors = data_offset + clusters * spc
    total_sectors = partition_start + volume_sectors
    sectors[0] = _mbr(mbr_type, partition_start, volume_sectors)

    vbr = bytearray(SECTOR_SIZE)
    vbr[0:3] = b"\xEB\x58\x90"
    vbr[3:11] = b"FUJIMOD "
    struct.pack_into("<H", vbr, 11, SECTOR_SIZE)
    vbr[13] = spc
    struct.pack_into("<H", vbr, 14, reserved)
    vbr[16] = num_fats
    struct.pack_into("<H", vbr, 17, root_ent_cnt)
    struct.pack_into("<H", vbr, 19, 0)
    vbr[21] = 0xF8
    struct.pack_into("<H", vbr, 22, 0 if fat32 else fat_sectors)
    struct.pack_into("<H", vbr, 24, 63)
    struct.pack_into("<H", vbr, 26, 255)
    struct.pack_into("<I", vbr, 28, partition_start)
    struct.pack_into("<I", vbr, 32, volume_sectors)
    if fat32:
        struct.pack_into("<I", vbr, 36, fat_sectors)
        struct.pack_into("<H", vbr, 40, 0)
        struct.pack_into("<H", vbr, 42, 0)
        struct.pack_into("<I", vbr, 44, 2)  # root cluster 2
        struct.pack_into("<H", vbr, 48, 1)  # FSInfo
        struct.pack_into("<H", vbr, 50, 6)  # backup boot
        vbr[66] = 0x29
        vbr[82:90] = b"FAT32   "
    else:
        vbr[38] = 0x29
        vbr[54:62] = b"FAT16   "
    vbr[0x1FE] = 0x55
    vbr[0x1FF] = 0xAA
    sectors[partition_start] = vbr

    first_file_cluster = 3 if fat32 else 2
    file_clusters = max(1, math.ceil(len(file_data) / (spc * SECTOR_SIZE))) if file_data else 0

    fat0 = bytearray(SECTOR_SIZE)
    if fat32:
        struct.pack_into("<III", fat0, 0, 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF)
        for idx in range(file_clusters):
            cl = first_file_cluster + idx
            nxt = cl + 1 if idx + 1 < file_clusters else 0x0FFFFFFF
            struct.pack_into("<I", fat0, cl * 4, nxt)
    else:
        struct.pack_into("<HH", fat0, 0, 0xFFF8, 0xFFFF)
        for idx in range(file_clusters):
            cl = first_file_cluster + idx
            nxt = cl + 1 if idx + 1 < file_clusters else 0xFFFF
            struct.pack_into("<H", fat0, cl * 2, nxt)
    sectors[partition_start + reserved] = fat0
    sectors[partition_start + reserved + fat_sectors] = bytearray(fat0)

    root_sec = bytearray(SECTOR_SIZE)
    if file_data:
        root_sec[0:11] = file_name_83
        root_sec[11] = 0x20
        struct.pack_into("<H", root_sec, 20, (first_file_cluster >> 16) & 0xFFFF)
        struct.pack_into("<H", root_sec, 26, first_file_cluster & 0xFFFF)
        struct.pack_into("<I", root_sec, 28, len(file_data))

    if fat32:
        root_lba = partition_start + data_offset
    else:
        root_lba = partition_start + reserved + num_fats * fat_sectors
    sectors[root_lba] = root_sec

    if file_data:
        data_lba = partition_start + data_offset + (first_file_cluster - 2) * spc
        for s_off in range(0, len(file_data), SECTOR_SIZE):
            part = file_data[s_off : s_off + SECTOR_SIZE]
            sec = bytearray(SECTOR_SIZE)
            sec[: len(part)] = part
            sectors[data_lba + s_off // SECTOR_SIZE] = sec

    _write_virtual_disk(path, total_sectors, sectors)


class FatFsExFatTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.exfat_driver = _build_driver("fatfs-exfat-boot-host", exfat=True)
        cls.fat32_only_driver = _build_driver("fatfs-fat32-boot-host", exfat=False)
        cls.temp = tempfile.TemporaryDirectory(prefix="fatfs-exfat-")
        cls.work = Path(cls.temp.name)

    @classmethod
    def tearDownClass(cls) -> None:
        cls.temp.cleanup()

    def _run(self, driver: Path, image: Path, path: str, *args: str) -> str:
        result = subprocess.run(
            [str(driver), str(image), path, *args],
            text=True,
            capture_output=True,
        )
        self.assertEqual(
            result.returncode, 0, f"{args}:\n{result.stdout}{result.stderr}"
        )
        return result.stdout.strip()

    def test_contiguous_nofatchain_4kib_and_unaligned(self) -> None:
        """Contiguous NoFatChain exFAT file around 4 KiB (with zeroed FAT entries)."""
        for size in (4096, 4321):
            with self.subTest(size=size):
                seed = 0x12340000 + size
                payload = _pattern_bytes(size, seed)
                crc = zlib.crc32(payload) & 0xFFFFFFFF
                # 4 KiB clusters (spc=8), file spans 1 or 2 clusters with NoFatChain=1
                # and NO FAT entries for clusters 10..11 to prove FAT is bypassed.
                cluster_bytes = 4096
                explicit = {
                    10 + idx: payload[idx * cluster_bytes : (idx + 1) * cluster_bytes]
                    for idx in range(math.ceil(size / cluster_bytes))
                }
                image = self.work / f"exfat-nofatchain-{size}.xfvs"
                _build_exfat_volume(
                    image,
                    sectors_per_cluster_shift=3,
                    root_entries=[
                        _exfat_file_entry_set("FFBOOT.BIN", 10, size, no_fat_chain=True)
                    ],
                    explicit_cluster_data=explicit,
                )
                out = self._run(
                    self.exfat_driver,
                    image,
                    "FFBOOT.BIN",
                    "--expect-fs-type",
                    "EXFAT",
                    "--expect-size",
                    str(size),
                    "--expect-crc32",
                    f"{crc:08x}",
                    "--verify-pattern",
                    str(seed),
                    "--expect-extents",
                    "1",
                )
                self.assertIn(f"bytes={size}", out)

    def test_fragmented_fat_chain_4kib(self) -> None:
        """Fragmented exFAT file (~4.5 KiB) across non-contiguous, out-of-order clusters."""
        # 1 KiB clusters (spc=2), file = 4609 bytes across 5 non-contiguous clusters.
        size = 4609
        seed = 0xF00D4609
        payload = _pattern_bytes(size, seed)
        crc = zlib.crc32(payload) & 0xFFFFFFFF
        chain = [12, 5, 19, 8, 14]
        cluster_bytes = 1024
        fat_links = {
            cl: (chain[idx + 1] if idx + 1 < len(chain) else 0xFFFFFFFF)
            for idx, cl in enumerate(chain)
        }
        explicit = {
            cl: payload[idx * cluster_bytes : (idx + 1) * cluster_bytes]
            for idx, cl in enumerate(chain)
        }
        image = self.work / "exfat-fragmented-4kib.xfvs"
        _build_exfat_volume(
            image,
            sectors_per_cluster_shift=1,
            root_entries=[
                _exfat_file_entry_set("FFBOOT.BIN", chain[0], size, no_fat_chain=False)
            ],
            fat_links=fat_links,
            explicit_cluster_data=explicit,
        )
        out = self._run(
            self.exfat_driver,
            image,
            "FFBOOT.BIN",
            "--expect-fs-type",
            "EXFAT",
            "--expect-size",
            str(size),
            "--expect-crc32",
            f"{crc:08x}",
            "--verify-pattern",
            str(seed),
            "--expect-extents",
            str(len(chain)),
        )
        self.assertIn(f"bytes={size}", out)

    def test_over_1gib_contiguous_nofatchain(self) -> None:
        """Over-1 GiB contiguous NoFatChain file using computed virtual sectors."""
        # 128 KiB clusters (spc=256); 8192 clusters = 1 GiB, plus 512 bytes = 1 GiB + 512 B.
        size = (1 << 30) + 512
        seed = 0xC0FFEE01
        spc = 256
        cluster_bytes = spc * SECTOR_SIZE
        n_clusters = math.ceil(size / cluster_bytes)  # 8193 clusters
        image = self.work / "exfat-1gib-nofatchain.xfvs"
        _build_exfat_volume(
            image,
            partition_start=8192,
            sectors_per_cluster_shift=8,
            cluster_count=12000,
            root_entries=[
                _exfat_file_entry_set("FFBOOT.BIN", 10, size, no_fat_chain=True)
            ],
            computed_cluster_runs=[(10, n_clusters, 0, seed)],
        )
        # Ensure the virtual image itself stays tiny (not storing 1 GiB).
        self.assertLess(image.stat().st_size, 128 * 1024)
        out = self._run(
            self.exfat_driver,
            image,
            "FFBOOT.BIN",
            "--expect-fs-type",
            "EXFAT",
            "--expect-size",
            str(size),
            "--verify-pattern",
            str(seed),
        )
        self.assertIn(f"bytes={size}", out)

    def test_over_1gib_fragmented_through_fat(self) -> None:
        """Over-1 GiB fragmented exFAT file across 3 out-of-order cluster runs."""
        # 128 KiB clusters (spc=256): 3 non-contiguous runs totaling 8195 clusters (>1 GiB).
        size = (1 << 30) + 3 * 131072 + 291
        seed = 0xBEEF1024
        spc = 256
        cluster_bytes = spc * SECTOR_SIZE
        run_specs = [
            (100, 3000),   # 3000 clusters
            (7000, 4000),  # 4000 clusters (forward jump)
            (3500, 1196),  # 1196 clusters (backward jump; total 8196 clusters)
        ]
        self.assertEqual(sum(n for _, n in run_specs), math.ceil(size / cluster_bytes))
        fat_links: dict[int, int] = {}
        computed_runs: list[tuple[int, int, int, int]] = []
        logical_offset = 0
        for run_idx, (start_cl, count) in enumerate(run_specs):
            computed_runs.append((start_cl, count, logical_offset, seed))
            logical_offset += count * cluster_bytes
            for offset in range(count - 1):
                fat_links[start_cl + offset] = start_cl + offset + 1
            last_cl = start_cl + count - 1
            fat_links[last_cl] = (
                run_specs[run_idx + 1][0]
                if run_idx + 1 < len(run_specs)
                else 0xFFFFFFFF
            )
        image = self.work / "exfat-1gib-fragmented.xfvs"
        _build_exfat_volume(
            image,
            partition_start=8192,
            sectors_per_cluster_shift=8,
            cluster_count=12000,
            root_entries=[
                _exfat_file_entry_set("FFBOOT.BIN", run_specs[0][0], size, no_fat_chain=False)
            ],
            fat_links=fat_links,
            computed_cluster_runs=computed_runs,
        )
        self.assertLess(image.stat().st_size, 256 * 1024)
        out = self._run(
            self.exfat_driver,
            image,
            "FFBOOT.BIN",
            "--expect-fs-type",
            "EXFAT",
            "--expect-size",
            str(size),
            "--verify-pattern",
            str(seed),
        )
        self.assertIn(f"bytes={size}", out)

    def test_different_root_layout_and_long_siblings(self) -> None:
        """Superfloppy and MBR volumes with relocated/multi-cluster root and long sibling names."""
        size = 4096
        seed = 0x77770001
        payload = _pattern_bytes(size, seed)
        crc = zlib.crc32(payload) & 0xFFFFFFFF

        # Put bitmap at cluster 3, upcase at cluster 5, root across clusters [7, 11]
        # with 512-byte clusters (spc=1, 16 dir entries per cluster). Fill cluster 7
        # with volume label, deleted entry, subdirectory, marble_init.bin, and a
        # 200-char filename so lowercase "ffboot.bin" lands in cluster 11!
        long_name = "A" * 196 + ".bin"
        entries = [
            _exfat_volume_label_entry("XE5_EXFAT"),
            _exfat_deleted_entry_set("OLD_FFBOOT.BIN"),
            _exfat_file_entry_set("DCIM", 20, 512, no_fat_chain=True, attributes=0x10),
            _exfat_file_entry_set("marble_init.bin", 21, 512, no_fat_chain=True),
            _exfat_file_entry_set(long_name, 22, 512, no_fat_chain=True),
            _exfat_file_entry_set("ffboot.bin", 30, size, no_fat_chain=True),
        ]
        # 8 clusters of 512 B for 4096-byte file.
        explicit = {30 + i: payload[i * 512 : (i + 1) * 512] for i in range(8)}
        for name, use_mbr, part_start in (
            ("superfloppy", False, 0),
            ("mbr-relocated", True, 8192),
        ):
            with self.subTest(layout=name):
                image = self.work / f"exfat-layout-{name}.xfvs"
                _build_exfat_volume(
                    image,
                    partition_start=part_start,
                    use_mbr=use_mbr,
                    sectors_per_cluster_shift=0,
                    cluster_count=1024,
                    bitmap_cluster=3,
                    upcase_cluster=5,
                    root_cluster=7,
                    root_cluster_chain=[7, 11],
                    root_entries=entries,
                    explicit_cluster_data=explicit,
                )
                out = self._run(
                    self.exfat_driver,
                    image,
                    "FFBOOT.BIN",
                    "--expect-fs-type",
                    "EXFAT",
                    "--expect-size",
                    str(size),
                    "--expect-crc32",
                    f"{crc:08x}",
                    "--verify-pattern",
                    str(seed),
                )
                self.assertIn(f"bytes={size}", out)

    def test_fat32_volume_still_works(self) -> None:
        """FAT32 volume mounts and reads FFBOOT.BIN under both exFAT and FAT32-only builds."""
        size = 4321
        seed = 0xFA732001
        payload = _pattern_bytes(size, seed)
        crc = zlib.crc32(payload) & 0xFFFFFFFF
        image = self.work / "fat32-valid.xfvs"
        _build_fat32_or_fat16_volume(image, fat32=True, file_data=payload)
        for label, driver in (
            ("exfat-enabled", self.exfat_driver),
            ("fat32-only", self.fat32_only_driver),
        ):
            with self.subTest(build=label):
                out = self._run(
                    driver,
                    image,
                    "FFBOOT.BIN",
                    "--expect-fs-type",
                    "FAT32",
                    "--expect-size",
                    str(size),
                    "--expect-crc32",
                    f"{crc:08x}",
                    "--verify-pattern",
                    str(seed),
                )
                self.assertIn(f"bytes={size}", out)

    def test_non_fat_volumes_refused(self) -> None:
        """Zeroed and non-FAT (NTFS) volumes return FR_NO_FILESYSTEM."""
        blank = self.work / "blank.xfvs"
        _write_virtual_disk(blank, 4096, {})
        self._run(
            self.exfat_driver, blank, "FFBOOT.BIN", "--expect-mount", str(FR_NO_FILESYSTEM)
        )

        ntfs = self.work / "ntfs.xfvs"
        vbr = bytearray(SECTOR_SIZE)
        vbr[0:3] = b"\xEB\x52\x90"
        vbr[3:11] = b"NTFS    "
        vbr[0x1FE] = 0x55
        vbr[0x1FF] = 0xAA
        _write_virtual_disk(ntfs, 4096, {0: vbr})
        self._run(
            self.exfat_driver, ntfs, "FFBOOT.BIN", "--expect-mount", str(FR_NO_FILESYSTEM)
        )

    def test_refusal_cases(self) -> None:
        """Every unsupported layout, corruption, and opt-in boundary returns its error code."""
        payload = _pattern_bytes(4096, 0xABCD0001)

        # 1. Opt-in boundary: valid exFAT volume refused when X70_FATFS_EXFAT is unset.
        valid_exfat = self.work / "refuse-optin.xfvs"
        _build_exfat_volume(
            valid_exfat,
            root_entries=[_exfat_file_entry_set("FFBOOT.BIN", 10, 4096, no_fat_chain=True)],
            explicit_cluster_data={10: payload},
        )
        self._run(
            self.fat32_only_driver,
            valid_exfat,
            "FFBOOT.BIN",
            "--expect-mount",
            str(FR_NO_FILESYSTEM),
        )

        # 2. FAT16 volume refused by x70_fatfs_mount even when X70_FATFS_EXFAT is set.
        fat16 = self.work / "refuse-fat16.xfvs"
        _build_fat32_or_fat16_volume(fat16, fat32=False, file_data=payload)
        self._run(
            self.exfat_driver, fat16, "FFBOOT.BIN", "--expect-mount", str(FR_NO_FILESYSTEM)
        )

        # 3. TexFAT (NumberOfFats == 2) refused with FR_NO_FILESYSTEM (ff.c:3542).
        texfat = self.work / "refuse-texfat.xfvs"
        _build_exfat_volume(texfat, num_fats=2)
        self._run(
            self.exfat_driver, texfat, "FFBOOT.BIN", "--expect-mount", str(FR_NO_FILESYSTEM)
        )

        # 4. Unsupported exFAT revision (!= 0x0100) refused with FR_NO_FILESYSTEM (ff.c:3530).
        bad_ver = self.work / "refuse-version.xfvs"
        _build_exfat_volume(bad_ver, fs_revision=0x0200)
        self._run(
            self.exfat_driver, bad_ver, "FFBOOT.BIN", "--expect-mount", str(FR_NO_FILESYSTEM)
        )

        # 5. Non-512-byte sector size (4096 B) refused with FR_NO_FILESYSTEM (ff.c:3532).
        bad_ss = self.work / "refuse-sector-size.xfvs"
        _build_exfat_volume(bad_ss, bytes_per_sector_shift=12)
        self._run(
            self.exfat_driver, bad_ss, "FFBOOT.BIN", "--expect-mount", str(FR_NO_FILESYSTEM)
        )

        # 6. Volume >= 2 TiB (maxlba >= 2^32, FF_LBA64 == 0) refused (ff.c:3537).
        over_2tib = self.work / "refuse-over-2tib.xfvs"
        _build_exfat_volume(
            over_2tib,
            partition_start=2048,
            volume_length_override=0x100000000,
            disk_sectors_override=0xFFFFFFFF,
        )
        self._run(
            self.exfat_driver,
            over_2tib,
            "FFBOOT.BIN",
            "--expect-mount",
            str(FR_NO_FILESYSTEM),
        )

        # 7. GPT protective MBR (0xEE, FF_LBA64 == 0) refused with FR_NO_FILESYSTEM (ff.c:3421).
        gpt = self.work / "refuse-gpt.xfvs"
        _build_exfat_volume(gpt, use_mbr=True, mbr_type=0xEE, partition_start=2048)
        # Protective MBR points to LBA 1 (GPT header, not an exFAT VBR).
        gpt_sectors: dict[int, bytearray] = {
            0: _mbr(0xEE, 1, 0xFFFFFFFF),
            1: bytearray(b"EFI PART" + bytes(SECTOR_SIZE - 8)),
        }
        _write_virtual_disk(gpt, 8192, gpt_sectors)
        self._run(
            self.exfat_driver, gpt, "FFBOOT.BIN", "--expect-mount", str(FR_NO_FILESYSTEM)
        )

        # 8. Missing allocation bitmap in root directory refused (ff.c:3562).
        no_bitmap = self.work / "refuse-no-bitmap.xfvs"
        _build_exfat_volume(no_bitmap, include_bitmap_entry=False)
        self._run(
            self.exfat_driver,
            no_bitmap,
            "FFBOOT.BIN",
            "--expect-mount",
            str(FR_NO_FILESYSTEM),
        )

        # 9. Fragmented allocation bitmap refused (ff.c:3576).
        frag_bitmap = self.work / "refuse-frag-bitmap.xfvs"
        _build_exfat_volume(frag_bitmap, bitmap_chain=[2, 9])
        self._run(
            self.exfat_driver,
            frag_bitmap,
            "FFBOOT.BIN",
            "--expect-mount",
            str(FR_NO_FILESYSTEM),
        )

        # 10. Corrupted exFAT directory entry-set checksum -> FR_INT_ERR on open (ff.c:2188).
        bad_sum = self.work / "refuse-bad-xdir-sum.xfvs"
        _build_exfat_volume(
            bad_sum,
            root_entries=[
                _exfat_file_entry_set(
                    "FFBOOT.BIN", 10, 4096, no_fat_chain=True, corrupt_checksum=True
                )
            ],
            explicit_cluster_data={10: payload},
        )
        self._run(
            self.exfat_driver, bad_sum, "FFBOOT.BIN", "--expect-open", str(FR_INT_ERR)
        )

        # 11. Missing FFBOOT.BIN -> FR_NO_FILE on open (ff.c:2351).
        missing = self.work / "refuse-missing-file.xfvs"
        _build_exfat_volume(
            missing,
            root_entries=[_exfat_file_entry_set("MARBLE_INIT.BIN", 10, 512, no_fat_chain=True)],
        )
        self._run(
            self.exfat_driver, missing, "FFBOOT.BIN", "--expect-open", str(FR_NO_FILE)
        )

        # 12. FFBOOT.BIN is a directory -> FR_NO_FILE on open (ff.c:3921).
        is_dir = self.work / "refuse-dir-as-file.xfvs"
        _build_exfat_volume(
            is_dir,
            root_entries=[
                _exfat_file_entry_set(
                    "FFBOOT.BIN", 10, 4096, no_fat_chain=True, attributes=0x10
                )
            ],
        )
        self._run(
            self.exfat_driver, is_dir, "FFBOOT.BIN", "--expect-open", str(FR_NO_FILE)
        )

        # 13. Broken FAT chain mid-file (next cluster == 0) -> FR_INT_ERR on read (ff.c:4036).
        broken_chain = self.work / "refuse-broken-chain.xfvs"
        _build_exfat_volume(
            broken_chain,
            sectors_per_cluster_shift=1,  # 1 KiB clusters; 4096-byte file needs 4 clusters
            root_entries=[_exfat_file_entry_set("FFBOOT.BIN", 10, 4096, no_fat_chain=False)],
            fat_links={10: 11, 11: 0},  # broken chain at cluster 11
            explicit_cluster_data={10: payload[:1024], 11: payload[1024:2048]},
        )
        self._run(
            self.exfat_driver,
            broken_chain,
            "FFBOOT.BIN",
            "--expect-read",
            str(FR_INT_ERR),
        )

        # 14. Disk I/O error during mount and during read -> FR_DISK_ERR.
        mount_io_err = self.work / "refuse-mount-io-err.xfvs"
        _build_exfat_volume(mount_io_err, fail_lba=0)
        self._run(
            self.exfat_driver,
            mount_io_err,
            "FFBOOT.BIN",
            "--expect-mount",
            str(FR_DISK_ERR),
        )

        read_io_err = self.work / "refuse-read-io-err.xfvs"
        geom = _build_exfat_volume(
            read_io_err,
            root_entries=[_exfat_file_entry_set("FFBOOT.BIN", 10, 4096, no_fat_chain=True)],
            explicit_cluster_data={10: payload},
            fail_lba=2048 + 24 + 1 + (10 - 2) * 8,  # first data sector of cluster 10
        )
        # Re-write with exact computed data sector LBA for cluster 10.
        data_lba = geom["data_base"] + (10 - 2) * geom["spc"]
        _build_exfat_volume(
            read_io_err,
            root_entries=[_exfat_file_entry_set("FFBOOT.BIN", 10, 4096, no_fat_chain=True)],
            explicit_cluster_data={10: payload},
            fail_lba=data_lba,
        )
        self._run(
            self.exfat_driver,
            read_io_err,
            "FFBOOT.BIN",
            "--expect-read",
            str(FR_DISK_ERR),
        )


if __name__ == "__main__":
    unittest.main()
