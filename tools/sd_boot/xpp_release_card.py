"""Freestanding release-store inputs shared by the XPP loader and ROM test."""
from pathlib import Path
import subprocess

from tools.sd_v2_build import settings_codecs

INCLUDES = (
    'sd-host/include', 'sd-protocol/include', 'sd-fat-device/include', 'fatfs/include', 'fatfs/private', 'fatfs-store/include',
    'sd-boot-v2-store/include', 'sd-boot-v2-documents/include', 'boot-message/include',
    'settings/include', 'json/include', 'caches/include', 'caches/xpp/include', 'libc/include',
)
SOURCES = (
    'sd-host/exr2/sd_host.c', 'sd-host/exr2/sd_card.c', 'sd-host/exr2/sd_transfer.c',
    'sd-fat-device/fat_device.c', 'fatfs/upstream/ff.c', 'fatfs/upstream/ffunicode.c', 'fatfs/diskio.c',
    'fatfs/fatfs.c', 'fatfs-store/store.c', 'sd-boot-v2-store/ota_store.c',
    'boot-message/boot_message.c', 'caches/caches.c', 'caches/xpp/provider.c',
    'settings/json.c', 'json/json.c', 'libc/string.c',
    'sd-boot-v2-documents/generated/ota-system-manifest.generated.c',
    'sd-boot-v2-documents/generated/ota-state.generated.c',
)


def inputs(libs, component, compiler, *, exfat=False, settings_generated=None):
    settings = settings_codecs() if settings_generated is None else Path(settings_generated)
    includes = (settings, *(libs / name for name in INCLUDES))
    sources = (component / 'release_card.c', *(libs / name for name in SOURCES),
               settings / 'actions.c', settings / 'bindings.c')
    flags = ('-DXPP_CPU_CACHE_FREESTANDING', '-Wno-misleading-indentation',
             '-Wno-unused-function', *(('-DX70_FATFS_EXFAT',) if exfat else ()),
             *(f'-I{path}' for path in includes))
    # The A7 multilib uses Thumb routines. The ROM graph counts ARM instructions.
    archive = Path(subprocess.check_output(
        [compiler, '-march=armv5te', '-marm', '-mfloat-abi=soft', '-print-libgcc-file-name'],
        text=True, timeout=30).strip())
    return sources, flags, archive
