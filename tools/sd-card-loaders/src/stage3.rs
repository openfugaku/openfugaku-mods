//! Build the EXR II stage-3 boot program loaded from a release.
use object::{Object, ObjectSection, ObjectSymbol};
use serde_json::json;
use std::{collections::BTreeMap, env, fs, path::{Path, PathBuf}, process::Command};

use super::run;

const BASE: u64 = 0x1d020000;
const CAPACITY: u64 = 0x20000;
const IMAGE_LIMIT: u64 = 0x1e000;
const STACK_BYTES: u64 = 0x2000;
const PATCH_BUFFER: u64 = 0x1d040000;
const PATCH_BUFFER_CAPACITY: u64 = 0x2e0000;

pub(crate) fn sources(root: &Path, settings_generated: &Path) -> Vec<(&'static str, PathBuf)> {
    let lib = root.join("decomp/mods/lib");
    let stage3 = root.join("firmware/exr-processor/sd-boot-v2-stage3");
    let sources = [
        ("entry.S", stage3.join("entry.S")),
        ("stage3.c", stage3.join("stage3.c")),
        ("sd_host.c", lib.join("sd-host/exr2/sd_host.c")),
        ("sd_card.c", lib.join("sd-host/exr2/sd_card.c")),
        ("sd_transfer.c", lib.join("sd-host/exr2/sd_transfer.c")),
        ("fat_device.c", lib.join("sd-fat-device/fat_device.c")),
        ("boot_card_bridge.c", root.join("firmware/exr-processor/boot/boot_card_bridge.c")),
        ("card_bridge.c", root.join("firmware/exr-processor/card-bridge/card_bridge.c")),
        ("card_bridge_volume.c", root.join("firmware/exr-processor/card-bridge/card_bridge_volume.c")),
        ("ff.c", lib.join("fatfs/upstream/ff.c")),
        ("diskio.c", lib.join("fatfs/diskio.c")),
        ("fatfs.c", lib.join("fatfs/fatfs.c")),
        ("fatfs_store.c", lib.join("fatfs-store/store.c")),
        ("fatfs_store_overwrite.c", lib.join("fatfs-store/overwrite.c")),
        ("ota_store.c", lib.join("sd-boot-v2-store/ota_store.c")),
        ("patch_format.c", lib.join("boot-patch-format/format.c")),
        ("boot_patch.c", lib.join("patching/camera/boot_patch.c")),
        ("boot_files_load.c", lib.join("boot-files/load.c")),
        ("cache_arm32.c", lib.join("caches/exr2/boot/cache_arm32.c")),
        ("word_access.c", lib.join("word-access/word_access.c")),
        ("boot_caches.c", lib.join("exr2-boot-caches/boot_caches.c")),
        ("caches.c", lib.join("caches/caches.c")),
        ("caches_provider.c", lib.join("caches/exr2/provider.c")),
        ("cache_armv7.c", lib.join("caches/exr2/arch/arm32/cache_armv7.c")),
        ("restart.c", lib.join("restart/exr2/restart.c")),
        ("boot_message.c", lib.join("boot-message/boot_message.c")),
        ("settings_json.c", lib.join("settings/json.c")),
        ("json.c", lib.join("json/json.c")),
        ("string.c", lib.join("libc/string.c")),
        ("division_by_zero.c", lib.join("compiler-runtime/arch/arm32/division_by_zero.c")),
    ];
    let extra: [(&str, PathBuf); 9] = [
        ("actions.c", settings_generated.join("actions.c")),
        ("bindings.c", settings_generated.join("bindings.c")),
        ("ota-release-file.c", lib.join("sd-boot-v2-documents/generated/ota-release-file.generated.c")),
        ("ota-release-manifest.c", lib.join("sd-boot-v2-documents/generated/ota-release-manifest.generated.c")),
        ("ota-system-manifest.c", lib.join("sd-boot-v2-documents/generated/ota-system-manifest.generated.c")),
        ("ota-state.c", lib.join("sd-boot-v2-documents/generated/ota-state.generated.c")),
        ("ota-health.c", lib.join("sd-boot-v2-documents/generated/ota-health.generated.c")),
        ("boot_health.c", lib.join("sd-boot-v2-health/health.c")),
        ("boot_health_file.c", lib.join("sd-boot-v2-store/health_file.c")),
    ];
    sources.into_iter().chain(extra).collect()
}

pub fn build(check: bool) {
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let root = manifest.join("../..").canonicalize().unwrap();
    let lib = root.join("decomp/mods/lib");
    let toolchain = crate::native_toolchain(&root);
    let cc = toolchain.join("gcc-4.6.4/bin/arm-linux-gnueabi-gcc");
    let ld = toolchain.join("binutils/bin/arm-linux-gnueabi-ld");
    let objcopy = toolchain.join("binutils/bin/arm-linux-gnueabi-objcopy");
    let runtime = root.join(".tools/arm-runtime/13.2.rel1/libgcc.a");
    let version = Command::new(&cc)
        .arg("-dumpversion")
        .output()
        .expect("pinned GCC 4.6.4 missing; see decomp/toolchain/macos/README.md");
    assert!(version.status.success(), "cannot inspect pinned GCC 4.6.4");
    assert_eq!(String::from_utf8_lossy(&version.stdout).trim(), "4.6.4");
    assert!(runtime.is_file(), "verified ARM mod runtime missing; run python3 toolchains/arm_runtime.py");

    let output = root.join("out/firmware/exr-processor/sd-boot-v2-stage3");
    let work = output.join("target");
    if work.exists() {
        fs::remove_dir_all(&work).unwrap();
    }
    fs::create_dir_all(&work).unwrap();

    let stage3 = root.join("firmware/exr-processor/sd-boot-v2-stage3");
    let settings_generated = env::var_os("X70_SETTINGS_GENERATED_DIR")
        .map(PathBuf::from)
        .expect("canonical settings codec bundle missing; request it through the mod Ninja asset graph")
        .canonicalize()
        .expect("canonical settings codec bundle path is unavailable");
    for member in ["actions.c", "actions.generated.h", "bindings.c", "bindings.generated.h"] {
        assert!(settings_generated.join(member).is_file(), "settings codec bundle omits {member}");
    }
    super::boot_facts::card_bridges(&root, &work);
    let include = [
        work.clone(),
        stage3.clone(),
        root.join("firmware/exr-processor/boot"),
        lib.join("sd-host/include"),
        lib.join("sd-protocol/include"),
        lib.join("sd-fat-device/include"),
        root.join("firmware/exr-processor/card-bridge/include"),
        root.join("firmware/exr-processor/card-bridge"),
        lib.join("fatfs/include"),
        lib.join("fatfs/private"),
        lib.join("fatfs-store/include"),
        lib.join("sd-boot-v2-stage2-record/include"),
        lib.join("sd-boot-v2-stage2-record/exr2/include"),
        root.join("firmware/exr-processor/sd-boot-v2-stage2/include"),
        lib.join("sd-boot-v2-store/include"),
        lib.join("sd-boot-v2-health/include"),
        lib.join("sd-boot-v2-documents/include"),
        lib.join("sd-boot-v2-documents/generated"),
        lib.join("settings/include"),
        lib.join("json/include"),
        settings_generated.clone(),
        lib.join("settings"),
        lib.join("patching/include"),
        lib.join("boot-patch-format/include"),
        lib.join("boot-files/include"),
        lib.join("boot-handoff/include"),
        lib.join("restart/include"),
        lib.join("boot-message/include"),
        lib.join("caches/include"),
        lib.join("caches/exr2/include"),
        lib.join("compiler-runtime/include"),
        lib.join("exr2-boot-caches/include"),
        lib.join("libc/include"),
        lib.join("word-access/include"),
    ];
    let sources = sources(&root, &settings_generated);
    let mut objects = Vec::new();
    for (name, source) in &sources {
        let object = format!("{name}.o");
        let mut arguments = vec![
            "-std=gnu99",
            "-marm",
            "-mcpu=cortex-r4",
            "-mfloat-abi=soft",
            "-Os",
            "-ffreestanding",
            "-fno-builtin",
            "-fno-common",
            "-fno-pic",
            "-fno-pie",
            "-fno-stack-protector",
            "-fno-unwind-tables",
            "-fno-asynchronous-unwind-tables",
            "-ffunction-sections",
            "-fdata-sections",
            "-c",
        ];
        for directory in &include {
            arguments.push("-I");
            arguments.push(directory.to_str().unwrap());
        }
        arguments.push(source.to_str().unwrap());
        arguments.push("-o");
        arguments.push(&object);
        run(&cc, &arguments, &work);
        objects.push(object);
    }

    fs::write(
        work.join("stage3.ld"),
        format!(
            r#"
ENTRY(fm_stage3_entry)
SECTIONS {{
 .stage3 {BASE:#x} : {{
  KEEP(*(.start))
  *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*)
  . = ALIGN(4);
  __image_end = .;
 }}
 .bss (NOLOAD) : {{
  . = ALIGN(4);
  __bss_start = .;
  *(.bss .bss.* COMMON)
  . = ALIGN(8);
  __bss_end = .;
 }}
 .stage3_stack (NOLOAD) : {{
  . = ALIGN(8);
  __stack_bottom = .;
  . += {STACK_BYTES:#x};
  __stack_top = .;
 }}
 /DISCARD/ : {{ *(.comment) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) *(.eh_frame*) }}
}}
ASSERT(SIZEOF(.stage3) <= {IMAGE_LIMIT:#x}, "stage 3 image exceeds its stack-safe limit")
ASSERT(__stack_top <= {PATCH_BUFFER:#x}, "stage 3 BSS and stack reach the patch buffer")
"#
        ),
    )
    .unwrap();
    let mut link: Vec<String> = vec![
        "-T".into(),
        "stage3.ld".into(),
        "--gc-sections".into(),
        "--no-undefined".into(),
        "-o".into(),
        "stage3.elf".into(),
        "--start-group".into(),
    ];
    link.extend(objects.iter().cloned());
    link.push(runtime.to_string_lossy().into_owned());
    link.push("--end-group".into());
    let link_refs: Vec<&str> = link.iter().map(String::as_str).collect();
    run(&ld, &link_refs, &work);
    run(&objcopy, &["-O", "binary", "stage3.elf", "stage3.bin"], &work);

    let image = fs::read(work.join("stage3.bin")).unwrap();
    assert!(!image.is_empty() && image.len() as u64 <= IMAGE_LIMIT);
    let bytes = fs::read(work.join("stage3.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let symbols: BTreeMap<_, _> = elf
        .symbols()
        .filter_map(|s| Some((s.name().ok()?.to_string(), s.address())))
        .collect();
    let bss = elf.section_by_name(".bss").unwrap();
    let stack = elf.section_by_name(".stage3_stack").unwrap();
    let layout = serde_json::to_string_pretty(&json!({
        "schema": 1,
        "base": BASE,
        "capacity": CAPACITY,
        "image_limit": IMAGE_LIMIT,
        "image_bytes": image.len(),
        "entry": symbols["fm_stage3_entry"] - BASE,
        "patch_start": symbols["fm_boot_patch_crc_start"] - BASE,
        "return": symbols["fm_stage3_return"] - BASE,
        "main": symbols["fm_stage3_main"] - BASE,
        "bss_start": symbols["__bss_start"] - BASE,
        "bss_end": symbols["__bss_end"] - BASE,
        "bss_bytes": bss.size(),
        "stack_bytes": stack.size(),
        "stack_top": symbols["__stack_top"] - BASE,
        "patch_buffer": PATCH_BUFFER,
        "patch_buffer_capacity": PATCH_BUFFER_CAPACITY,
        "patch_path": "/firmware.patch",
        "firmware": "from-stage2-handoff",
    }))
    .unwrap()
        + "\n";
    fs::create_dir_all(&output).unwrap();
    let bin = output.join("sd-boot-v2-stage3.generated.bin");
    let json = output.join("sd-boot-v2-stage3.generated.json");
    if check {
        assert_eq!(fs::read(&bin).unwrap(), image, "{} differs", bin.display());
        assert_eq!(fs::read_to_string(&json).unwrap(), layout, "{} differs", json.display());
        println!("EXR II stage 3 image matches ({} bytes)", image.len());
    } else {
        for (path, data) in [(&bin, image.as_slice()), (&json, layout.as_bytes())] {
            if fs::read(path).ok().as_deref() != Some(data) {
                let temporary = path.with_extension(format!("{}.tmp", std::process::id()));
                fs::write(&temporary, data).unwrap();
                fs::rename(&temporary, path).unwrap();
                println!("wrote {}", path.display());
            }
        }
    }
}
