//! Build FujiMod recovery SD loaders with the pinned toolchains and write the
//! compiled image and its layout to the target’s output directory.
//!
//! cargo run --manifest-path tools/sd-card-loaders/Cargo.toml -- <sd-boot-v1-exr|sd-boot-v2-stage1-internal-flash|sd-boot-v2-stage2|sd-boot-v2-stage3|sd-boot-v2-stage1-sd-card|sd-boot-v2-stage1-recovery|sd-boot-v1-xp4|sd-boot-v1-xp4-sd-card-fast-read|sd-boot-v1-xp5|sd-boot-v1-xp5-internal-flash|sd-boot-v1-xp5-xe5|green-led|sd-boot-v1-footer-reader|sd-boot-v1-startup-lamp|sd-boot-v1-xpp-preloaded> [--check]
use object::{Object, ObjectSection, ObjectSymbol};
use serde_json::json;
use std::{
    collections::BTreeMap,
    env, fs,
    path::{Path, PathBuf},
    process::Command,
};

mod boot_facts;
mod exr;
mod footer_reader;
mod green_led;
mod sd_boot_v2_stage1_card_bridge;
mod sd_boot_v2_stage1_internal_flash;
mod sd_boot;
mod stage1_recovery;
mod stage2;
mod stage3;
mod startup_lamp;
mod xp4_sd_card_fast_read;
mod xpp_preloaded;

const BASE: u64 = 0x100000;

fn run(program: &Path, args: &[&str], work: &Path) {
    let output = Command::new(program)
        .args(args)
        .current_dir(work)
        .output()
        .unwrap_or_else(|e| panic!("cannot run {}: {e}", program.display()));
    assert!(
        output.status.success(),
        "{} failed:\n{}",
        program.display(),
        String::from_utf8_lossy(&output.stderr)
    );
}

fn copy_into(work: &Path, sources: &[PathBuf]) {
    for source in sources {
        fs::copy(source, work.join(source.file_name().unwrap()))
            .unwrap_or_else(|e| panic!("cannot copy {}: {e}", source.display()));
    }
}

fn main() {
    let args: Vec<String> = env::args().skip(1).collect();
    let check = args.iter().any(|a| a == "--check");
    let loaders: Vec<&str> = args.iter().map(String::as_str).filter(|a| *a != "--check").collect();
    match loaders.as_slice() {
        ["sd-boot-v2-source-inputs"] => {
            let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..").canonicalize().unwrap();
            let inputs = stage2::sources(&root, &root.join("decomp/mods/lib/settings/generated")).into_iter()
                .chain(stage3::sources(&root, &root.join("decomp/mods/lib/settings/generated")))
                .map(|(_, path)| path.strip_prefix(&root).unwrap().to_owned())
                .collect::<std::collections::BTreeSet<_>>();
            println!("{}", serde_json::to_string(&inputs).unwrap());
        }
        ["sd-boot-v1-exr"] => exr::build(check),
        ["sd-boot-v2-stage1-internal-flash"] => sd_boot_v2_stage1_internal_flash::build(check),
        ["sd-boot-v2-stage1-card-bridge"] => sd_boot_v2_stage1_card_bridge::build(),
        ["sd-boot-v2-stage1-sd-card"] => sd_boot::build(check),
        ["sd-boot-v2-stage1-recovery"] => stage1_recovery::build(),
        ["sd-boot-v2-stage2"] => stage2::build(check),
        ["sd-boot-v2-stage3"] => stage3::build(check),
        ["green-led"] => green_led::build(check),
        ["sd-boot-v1-xp4"] => xp4(check),
        ["sd-boot-v1-xp4-sd-card-fast-read"] => xp4_sd_card_fast_read::build(check),
        ["sd-boot-v1-footer-reader"] => footer_reader::build(check),
        ["sd-boot-v1-startup-lamp"] => startup_lamp::build(check),
        ["sd-boot-v1-xpp-preloaded"] => xpp_preloaded::build(check),
        ["sd-boot-v1-xp5"] => xp5(check, Xp5Build::Default),
        ["sd-boot-v1-xp5-speed"] => xp5(check, Xp5Build::Speed),
        ["sd-boot-v1-xp5-internal-flash"] => xp5(check, Xp5Build::InternalFlash),
        ["sd-boot-v1-xp5-xe5"] => xp5(check, Xp5Build::Xe5CardStart),
        _ => panic!("usage: sd-card-loaders <sd-boot-v1-exr|sd-boot-v2-stage1-internal-flash|sd-boot-v2-stage2|sd-boot-v2-stage3|sd-boot-v2-stage1-sd-card|sd-boot-v2-stage1-recovery|sd-boot-v1-xp4|sd-boot-v1-xp4-sd-card-fast-read|sd-boot-v1-xp5|sd-boot-v1-xp5-internal-flash|sd-boot-v1-xp5-xe5|green-led|sd-boot-v1-footer-reader|sd-boot-v1-startup-lamp|sd-boot-v1-xpp-preloaded> [--check]"),
    }
}

/// The XP5 loader builds, all from the same sources. All four enable `X70_FATFS_EXFAT`
/// (`ffunicode.c`, FatFs compiled with `-Os`). `Default` is the
/// card-resident loader. `InternalFlash` is compiled with `-DXP5_INTERNAL_FLASH`: the card carries
/// the RAM image alone and the installed flash stays attached. `Xe5CardStart` gates off diagnostic
/// telemetry, the stop-5 result writer, card-resident setup entry points, and unused
/// `setup_sd_board` operations. It keeps the extent/zero-run image read with the instruction cache
/// on, and enables `XP5_NOR_PREPARE`, `XP5_SD_INHERITED`, `XP5_FAIL_PATTERN`, and
/// `X70_FATFS_EXFAT`, sizing the prelude stack to 640 bytes so it fits X-E5's `0x7800` SRAM window.
#[derive(Clone, Copy, PartialEq)]
enum Xp5Build {
    Default,
    /// The default build with the boot-speed options (`-DXP5_SPEED`, `speed.h`): LZ4 file,
    /// CMD6 high speed and SDMA, all off unless the card sets them.
    Speed,
    InternalFlash,
    Xe5CardStart,
}

fn xp5(check: bool, build: Xp5Build) {
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let root = manifest.join("../..").canonicalize().unwrap();
    let lib = root.join("decomp/mods/lib");
    let toolchain = root.join(".tools/toolchains/aarch64/native");
    let cc = toolchain.join("gcc-9.2.1/bin/aarch64-none-elf-gcc");
    let ld = toolchain.join("binutils/bin/aarch64-none-elf-ld");
    let version = Command::new(&cc)
        .arg("-dumpfullversion")
        .output()
        .unwrap_or_else(|_| panic!("pinned GCC 9.2.1 missing; see decomp/toolchain/aarch64/README.md"));
    assert_eq!(String::from_utf8_lossy(&version.stdout).trim(), "9.2.1");

    let work = manifest.join(match build {
        Xp5Build::Default => "target/xp5",
        Xp5Build::Speed => "target/xp5-speed",
        Xp5Build::InternalFlash => "target/xp5-internal-flash",
        Xp5Build::Xe5CardStart => "target/xp5-xe5",
    });
    if work.exists() {
        fs::remove_dir_all(&work).unwrap();
    }
    fs::create_dir_all(&work).unwrap();
    let sources = root.join("firmware/x-processor-5/sd-boot-v1-loader");
    copy_into(
        &work,
        &[
            "board.c", "board.h", "xh2_host.c", "xh2_host.h", "loader.c", "flash_boot.c", "flash_boot.h",
            "setup_entry.c", "setup_entry.S", "card_boot.h", "handoff_result.h", "internal_flash.h",
            "speed.h", "speed_loader.inc",
        ]
        .map(|f| sources.join(f)),
    );
    copy_into(
        &work,
        &[
            "sd-host/xp5/sd_host.c",
            "sd-host/xp5/sd_card.c",
            "sd-host/xp5/sd_pio.c",
            "sd-host/xp5/sd_inherited.c",
            "sd-host/xp5/include/sd_host.h",
            "sd-protocol/include/fm_sd_identify.h",
            "sd-protocol/include/fm_sd_protocol.h",
            "sd-protocol/include/fm_sd_session.h",
            "sd-host/xp5/include/sd_card.h",
            "sd-host/xp5/include/sd_pio.h",
            "marble-status-lamp/include/marble_led_packet.h",
            "fatfs/upstream/ff.c",
            "fatfs/upstream/ff.h",
            "fatfs/private/ffconf.h",
            "fatfs/private/diskio.h",
            "fatfs/include/x70_fatfs.h",
            "fatfs/diskio.c",
            "fatfs/fatfs.c",
            "libc/string.c",
            "libc/include/string.h",
            "libc/include/fm_memory_copy.h",
            "card-result/card_result.c",
            "card-result/include/card_result.h",
            "checksum/crc32.c",
            "checksum/include/x70_checksum.h",
            "aarch64-boot/boot.S",
            "aarch64-boot/include/aarch64_boot.h",
            "word-access/word_access.c",
            "word-access/include/fm_word_access.h",
        ]
        .map(|f| lib.join(f)),
    );
    copy_into(&work, &[lib.join("fatfs/upstream/ffunicode.c")]);
    fs::write(
        work.join("bindings.c"),
        "#include \"board.h\"\nconst struct setup_sd_board setup_sd_board = {0};\nconst struct setup_sd_host_prelude setup_sd_host_prelude = {0};\nconst struct setup_sd_host_variants setup_sd_host_variants = {0};\nconst struct setup_sd_handoff_ranges setup_sd_handoff_ranges = {0};\nconst struct setup_sd_secondary_release setup_sd_secondary_release = {0};\n",
    )
    .unwrap();

    let units = [
        "bindings.c", "loader.c", "board.c", "xh2_host.c", "sd_host.c", "sd_card.c", "sd_pio.c",
        "sd_inherited.c", "ff.c", "ffunicode.c", "diskio.c", "fatfs.c", "string.c", "card_result.c", "crc32.c",
        "boot.S", "flash_boot.c", "setup_entry.c", "setup_entry.S", "word_access.c",
    ];
    let mut objects = Vec::new();
    for source in units {
        let output = format!("{source}.o");
        let fatfs_unit = matches!(source, "ff.c" | "ffunicode.c" | "diskio.c" | "fatfs.c");
        let opt = if fatfs_unit { "-Os" } else { "-O2" };
        let mut args = vec![
            "-ffreestanding", "-fno-pic", "-fno-pie", "-fno-stack-protector", "-fno-lto",
            "-fno-common", "-ffunction-sections", "-fdata-sections",
            "-fno-asynchronous-unwind-tables", opt, "-mstrict-align", "-fstack-usage",
            "-mcpu=cortex-a53", "-fno-omit-frame-pointer", "-mgeneral-regs-only",
            "-DX70_FATFS_BOOT",
        ];
        match build {
            Xp5Build::Default => args.push("-DX70_FATFS_EXFAT"),
            Xp5Build::Speed => args.extend([
                "-DXP5_SPEED",
                "-DMARBLE_SD_SPEED",
                "-DX70_FATFS_EXFAT",
            ]),
            Xp5Build::InternalFlash => args.extend([
                "-DXP5_INTERNAL_FLASH",
                "-DX70_FATFS_EXFAT",
            ]),
            Xp5Build::Xe5CardStart => args.extend([
                "-DXP5_NOR_PREPARE",
                "-DXP5_SD_INHERITED",
                "-DXP5_FAIL_PATTERN",
                "-DXP5_HANDOFF_RESULT=0",
                "-DXP5_DIAGNOSTIC_TELEMETRY=0",
                "-DXP5_EXTENT_ZERO_RUNS=1",
                "-DXP5_CARD_BOOT=0",
                "-DXP5_BOARD_OPERATIONS=0",
                "-DXP5_SETUP_STACK_BYTES=640",
                "-DX70_FATFS_EXFAT",
            ]),
        }
        args.extend(["-I", ".", "-c", source, "-o", &output]);
        run(&cc, &args, &work);
        objects.push(output);
    }
    let linker_script = match build {
        Xp5Build::Default | Xp5Build::Speed | Xp5Build::InternalFlash => r#"
ENTRY(xp5_setup_entry)
SECTIONS {
 .text 0x100000 : { KEEP(*setup_entry.S.o(.text)) KEEP(*loader.c.o(.text.setup_sd_initialize))
   KEEP(*loader.c.o(.text.setup_sd_phy_imem)) KEEP(*loader.c.o(.text.setup_sd_phy_dmem))
   KEEP(*loader.c.o(.text.setup_sd_layout_marker)) KEEP(*loader.c.o(.text.setup_sd_flash_info))
   KEEP(*loader.c.o(.text.setup_sd_firmware_read)) KEEP(*loader.c.o(.text.setup_sd_training_backup))
   KEEP(*loader.c.o(.text.setup_sd_firmware_initialize))
   *(.text .text.*) }
 .rodata : { *(.rodata .rodata.*) }
 .data : { *(.data .data.*) }
 .bss : { *(.bss .bss.* COMMON) }
 /DISCARD/ : { *(.comment) *(.note.GNU-stack) *(.ARM.attributes) *(.eh_frame*) }
}
PROVIDE(boot_setup_initialize = 0x0c0000);
PROVIDE(boot_setup_delay = 0x0c0200);
"#,
        Xp5Build::Xe5CardStart => r#"
ENTRY(xp5_setup_entry)
SECTIONS {
 .text 0x100000 : { KEEP(*setup_entry.S.o(.text)) KEEP(*loader.c.o(.text.setup_sd_initialize))
   *(.text .text.*) }
 .rodata : { *(.rodata .rodata.*) }
 .data : { *(.data .data.*) }
 .bss : { *(.bss .bss.* COMMON) }
 /DISCARD/ : { *(.comment) *(.note.GNU-stack) *(.ARM.attributes) *(.eh_frame*) }
}
PROVIDE(boot_setup_initialize = 0x0c0000);
PROVIDE(boot_setup_delay = 0x0c0200);
"#,
    };
    fs::write(work.join("loader.ld"), linker_script).unwrap();
    let mut link = vec!["-T", "loader.ld", "--gc-sections", "--emit-relocs", "-o", "loader.elf"];
    link.extend(objects.iter().map(String::as_str));
    run(&ld, &link, &work);

    let bytes = fs::read(work.join("loader.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let symbols: BTreeMap<_, _> = elf
        .symbols()
        .filter_map(|s| Some((s.name().ok()?.to_string(), s.address())))
        .collect();
    let mut image = Vec::new();
    for name in [".text", ".rodata", ".data", ".bss"] {
        if let Some(section) = elf.section_by_name(name) {
            let offset = (section.address() - BASE) as usize;
            image.resize(offset + section.size() as usize, 0);
            let data = section.data().unwrap();
            image[offset..offset + data.len()].copy_from_slice(data);
        }
    }

    const HEADER_BYTES: usize = 0x800;
    let extension_bytes = match build {
        Xp5Build::Xe5CardStart => 0x7800,
        // Tightest standard XP5 SRAM extension window (`gfx100rf-114`: 0x18800).
        Xp5Build::Default | Xp5Build::Speed | Xp5Build::InternalFlash => 0x18800,
    };
    assert!(
        image.len() + HEADER_BYTES <= extension_bytes,
        "XP5 loader and header exceed the SRAM extension by {} bytes",
        image.len() + HEADER_BYTES - extension_bytes
    );

    // The pre-setup prelude must have a static, bounded stack and no indirect
    // or external transfers before stock setup runs.
    let functions: BTreeMap<_, _> = elf
        .symbols()
        .filter(|s| s.kind() == object::SymbolKind::Text && s.size() > 0 && s.address() >= BASE)
        .map(|s| (s.address(), (s.name().unwrap().to_string(), s.size())))
        .collect();
    let mut frames = BTreeMap::new();
    for source in ["flash_boot.c", "setup_entry.c"] {
        for line in fs::read_to_string(work.join(format!("{source}.su"))).unwrap().lines() {
            let fields: Vec<_> = line.split('\t').collect();
            assert_eq!(fields[2], "static", "Unbounded prelude stack");
            frames.insert(
                fields[0].rsplit(':').next().unwrap().to_string(),
                fields[1].parse::<usize>().unwrap(),
            );
        }
    }
    fn stack_depth(
        at: u64,
        image: &[u8],
        functions: &BTreeMap<u64, (String, u64)>,
        frames: &BTreeMap<String, usize>,
        path: &mut Vec<u64>,
    ) -> usize {
        assert!(!path.contains(&at), "Recursive prelude");
        let (name, size) = functions.get(&at).expect("Prelude has an external call");
        path.push(at);
        let mut child = 0;
        for (n, bytes) in image[(at - BASE) as usize..(at + size - BASE) as usize]
            .chunks_exact(4)
            .enumerate()
        {
            let word = u32::from_le_bytes(bytes.try_into().unwrap());
            assert!(
                ![0xd61f0000, 0xd63f0000, 0xd69f0000].contains(&(word & 0xfffffc1f)),
                "Indirect prelude transfer"
            );
            if word & 0x7c000000 == 0x14000000 {
                let target = (at as i64
                    + n as i64 * 4
                    + ((((word & 0x3ffffff) ^ 0x2000000) as i64 - 0x2000000) * 4))
                    as u64;
                if word & 0x80000000 != 0 || !(at..at + size).contains(&target) {
                    child = child.max(stack_depth(target, image, functions, frames, path));
                }
            }
        }
        path.pop();
        frames.get(name).expect("Missing GCC stack report") + child
    }
    let prelude_stack_max =
        stack_depth(symbols["xp5_setup_prepare"], &image, &functions, &frames, &mut Vec::new());
    assert!(
        prelude_stack_max + 512
            <= (symbols["xp5_setup_stack_top"] - symbols["xp5_setup_stack"]) as usize,
        "Prelude stack overflow"
    );

    let mut externals = Vec::new();
    for section in elf.sections() {
        for (at, rel) in section.relocations() {
            let object::RelocationFlags::Elf { r_type } = rel.flags() else {
                panic!("ELF relocation expected")
            };
            assert!(
                [261, 274, 275, 277, 278, 282, 283, 284, 285, 286, 299].contains(&r_type),
                "Nonportable guest relocation {r_type}"
            );
            let object::RelocationTarget::Symbol(index) = rel.target() else { continue };
            let name = elf.symbol_by_index(index).unwrap().name().unwrap();
            if name.starts_with("boot_setup_") {
                assert!([282, 283].contains(&r_type), "Unexpected external relocation {r_type}");
                externals.push(json!({"offset": at - BASE, "kind": r_type, "symbol": name}));
            }
        }
    }

    let mut offsets = serde_json::Map::new();
    let mut names = match build {
        Xp5Build::Default | Xp5Build::Speed | Xp5Build::InternalFlash => vec![
            "xp5_setup_entry", "xp5_setup_configuration", "xp5_setup_return_branch", "xp5_setup_stack",
            "xp5_setup_stack_top", "setup_sd_initialize", "setup_sd_request", "setup_sd_progress",
            "setup_sd_board_initialize", "setup_sd_board_host_initialize", "sd_card_initialize",
            "setup_sd_board", "setup_sd_host_prelude", "setup_sd_host_variants",
            "setup_sd_handoff_ranges", "setup_sd_secondary_release", "a64_boot_arrivals",
            "setup_sd_host_observation_first", "setup_sd_host_variant_results",
            "xp5_xh2_host_continue", "xp5_xh2_host_trace",
            "a64_boot_ready", "a64_boot_zero_gate", "setup_sd_card_boot",
            "setup_sd_phy_imem", "setup_sd_phy_dmem", "setup_sd_layout_marker", "setup_sd_flash_info",
            "setup_sd_runtime", "setup_sd_firmware_read", "setup_sd_training_backup",
            "setup_sd_firmware_initialize",
        ],
        // When XP5_SD_INHERITED replaces the cold board path and the diagnostic and card-boot
        // gates are disabled, --gc-sections drops the cold board/host, diagnostic and card-boot
        // symbols. The extent read keeps the file seek and extent symbols.
        Xp5Build::Xe5CardStart => vec![
            "xp5_setup_entry", "xp5_setup_configuration", "xp5_setup_return_branch", "xp5_setup_stack",
            "xp5_setup_stack_top", "setup_sd_initialize", "setup_sd_request", "setup_sd_progress",
            "sd_card_initialize", "setup_sd_board", "setup_sd_secondary_release", "a64_boot_arrivals",
            "a64_boot_ready", "a64_boot_zero_gate",
        ],
    };
    match build {
        // Only the default build has the diagnostic stops and the stop-5 result file.
        Xp5Build::Default => names.extend([
            "setup_sd_error_blinks", "setup_sd_card_error_detail", "setup_sd_ocr_timeout_reason",
            "setup_sd_handoff_values",
        ]),
        Xp5Build::Speed => names.extend([
            "setup_sd_error_blinks", "setup_sd_card_error_detail", "setup_sd_ocr_timeout_reason",
            "setup_sd_handoff_values", "setup_sd_speed",
        ]),
        Xp5Build::InternalFlash => names.push("setup_sd_internal_flash"),
        Xp5Build::Xe5CardStart => {
            for dropped in [
                "setup_sd_board_initialize",
                "setup_sd_board_host_initialize",
                "setup_sd_host_prelude",
                "xp5_xh2_host_continue",
                "setup_sd_host_variants",
                "setup_sd_handoff_ranges",
                "setup_sd_handoff_values",
                "setup_sd_error_blinks",
                "setup_sd_card_error_detail",
                "setup_sd_ocr_timeout_reason",
                "setup_sd_host_observation_first",
                "setup_sd_host_variant_results",
                "xp5_xh2_host_trace",
                "setup_sd_card_boot",
                "setup_sd_phy_imem",
                "setup_sd_phy_dmem",
                "setup_sd_layout_marker",
                "setup_sd_flash_info",
                "setup_sd_runtime",
                "setup_sd_firmware_read",
                "setup_sd_training_backup",
                "setup_sd_firmware_initialize",
            ] {
                assert!(
                    !symbols.contains_key(dropped),
                    "expected gc-sections/gating to drop {dropped}"
                );
            }
        }
    }
    for name in names {
        offsets.insert(name.into(), json!(symbols[name] - BASE));
    }
    let layout = json!({
        "schema": 1,
        "image_bytes": image.len(),
        "prelude_stack_max": prelude_stack_max,
        "symbols": offsets,
        "externals": externals,
    });
    let layout = serde_json::to_string_pretty(&layout).unwrap() + "\n";

    let assets = root.join("fujimod/crates/recovery/assets");
    let stem = match build {
        Xp5Build::Default => "sd-boot-v1-xp5-loader",
        Xp5Build::Speed => "sd-boot-v1-xp5-speed-loader",
        Xp5Build::InternalFlash => "sd-boot-v1-xp5-internal-flash-loader",
        Xp5Build::Xe5CardStart => "sd-boot-v1-xp5-xe5-loader",
    };
    let bin = assets.join(format!("{stem}.generated.bin"));
    let json = assets.join(format!("{stem}.generated.json"));
    if check {
        assert!(fs::read(&bin).ok().as_deref() == Some(image.as_slice()), "{} differs", bin.display());
        assert!(fs::read_to_string(&json).ok().as_deref() == Some(layout.as_str()), "{} differs", json.display());
        println!("{stem} assets match ({} bytes)", image.len());
    } else {
        fs::create_dir_all(&assets).unwrap();
        fs::write(&bin, &image).unwrap();
        fs::write(&json, &layout).unwrap();
        println!("wrote {} ({} bytes) and {}", bin.display(), image.len(), json.display());
    }
}

/// The pinned GCC 4.6.4 install: `X70_NATIVE_TOOLCHAIN`, else the checkout's
/// Linux install on Linux, else its macOS install.
pub(crate) fn native_toolchain(root: &std::path::Path) -> PathBuf {
    env::var_os("X70_NATIVE_TOOLCHAIN").map(PathBuf::from).unwrap_or_else(|| {
        let linux = root.join(".tools/camera-native-toolchain-linux");
        if cfg!(target_os = "linux") && linux.is_dir() {
            linux
        } else {
            root.join(".tools/camera-native-toolchain")
        }
    })
}

fn xp4(check: bool) {
    const FFINIT_BASE: u64 = 0x104000;
    const PRELOAD_BASE: u64 = 0x1a0000;
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let root = manifest.join("../..").canonicalize().unwrap();
    let toolchain = native_toolchain(&root);
    let cc = toolchain.join("gcc-4.6.4/bin/arm-linux-gnueabi-gcc");
    let ld = toolchain.join("binutils/bin/arm-linux-gnueabi-ld");
    let version = Command::new(&cc).arg("-dumpversion").output().unwrap_or_else(|_| {
        panic!("pinned GCC 4.6.4 missing; see decomp/toolchain/README.md")
    });
    assert!(version.status.success(), "Cannot query pinned GCC 4.6.4");
    assert_eq!(String::from_utf8_lossy(&version.stdout).trim(), "4.6.4");
    let work = manifest.join("target/xp4");
    if work.exists() {
        fs::remove_dir_all(&work).unwrap();
    }
    fs::create_dir_all(&work).unwrap();
    let sources = root.join("firmware/x-processor-4/sd-boot-v1-loader");
    let common = [
        "-marm", "-march=armv7-a", "-mfloat-abi=soft", "-fno-common",
        "-fno-asynchronous-unwind-tables", "-fno-builtin", "-ffreestanding",
    ];
    fs::write(work.join("ffinit-bindings.c"), r#"#include "ffinit.h"
const ff_u8 ffinit_boot_header[2048] = {0};
const ff_u8 ffinit_setup_data[4] = {0};
const ff_u32 ffinit_crc_table[256] = {0};
const struct ffinit_config ffinit_config = {0,0,0,0,0,0,0,0,ffinit_setup_data};
"#).unwrap();
    let include = format!("-I{}", sources.display());
    let mut flags = common.to_vec();
    // Keep the original compiler, flags and declaration/link order so moving
    // the sources does not change the camera-proven FFINIT layout.
    flags.extend([
        "-ffunction-sections", "-fdata-sections", "-O1", "-fno-omit-frame-pointer",
        "-O2", "-fomit-frame-pointer", "-mcpu=cortex-a9", "-fno-delete-null-pointer-checks",
        &include,
    ]);
    for (source, object) in [
        (work.join("ffinit-bindings.c"), "bindings.o"),
        (sources.join("loader.c"), "loader.o"),
        (sources.join("entry.S"), "entry.o"),
    ] {
        let mut args = flags.clone();
        args.extend(["-c", source.to_str().unwrap(), "-o", object]);
        run(&cc, &args, &work);
    }
    fs::write(work.join("ffinit.ld"), r#"ENTRY(ffinit_entry)
SECTIONS {
 .text 0x104000 : { KEEP(*(.text .text.*)) }
 .rodata : { KEEP(*(.rodata .rodata.*)) }
 .data : { *(.data .data.*) }
 .bss : { *(.bss .bss.* COMMON) }
 /DISCARD/ : { *(.comment) *(.note.GNU-stack) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) }
}
PROVIDE(ffinit_stock_resume = 0x100004);
PROVIDE(ffinit_stack_top = 0x11d000);
"#).unwrap();
    run(&ld, &["-T", "ffinit.ld", "--gc-sections", "--emit-relocs", "-o", "ffinit.elf",
        "bindings.o", "loader.o", "entry.o"], &work);
    let bytes = fs::read(work.join("ffinit.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let symbols: BTreeMap<_, _> = elf.symbols()
        .filter_map(|s| Some((s.name().ok()?.to_string(), s.address())))
        .collect();
    let text = elf.section_by_name(".text").unwrap();
    let rodata = elf.section_by_name(".rodata").unwrap();
    let suffix_at = symbols["ffinit_setup_data"] + 4;
    let suffix = &rodata.data().unwrap()[(suffix_at - rodata.address()) as usize..];
    let mut image = text.data().unwrap().to_vec();
    let offsets: serde_json::Map<_, _> = symbols.iter()
        .filter(|(name, _)| name.starts_with("ffinit_")
            && !["ffinit_stack_top", "ffinit_stock_resume"].contains(&name.as_str()))
        .map(|(name, address)| (name.clone(), json!(address - FFINIT_BASE)))
        .collect();
    let mut fixups = Vec::new();
    for (offset, rel) in text.relocations() {
        let object::RelocationFlags::Elf { r_type } = rel.flags() else {
            panic!("ELF relocation expected")
        };
        if ![2, 43, 44].contains(&r_type) {
            assert!([28, 29].contains(&r_type), "Unexpected ARM relocation: {r_type}");
            continue;
        }
        let at = (offset - text.address()) as usize;
        let object::RelocationTarget::Symbol(index) = rel.target() else {
            panic!("ARM relocation symbol expected")
        };
        let symbol = elf.symbol_by_index(index).unwrap();
        let value = match symbol.name().unwrap() {
            "ffinit_stack_top" => -1,
            "ffinit_stock_resume" => -2,
            _ if r_type == 2 => {
                let word = u32::from_le_bytes(image[at..at + 4].try_into().unwrap());
                i64::from(word) - FFINIT_BASE as i64
            }
            _ => {
                assert_eq!(symbol.address(), symbols["ffinit_progress"],
                    "MOVW/MOVT relocation is not the progress anchor");
                (symbol.address() - FFINIT_BASE) as i64
            }
        };
        fixups.push(json!([at, r_type, value]));
    }
    let ffinit = json!({
        "symbols": offsets,
        "text": {"offset": 0, "size": image.len()},
        "suffix": {"offset": image.len(), "size": suffix.len()},
        "fixups": fixups,
    });
    image.extend_from_slice(suffix);

    let preload_source = root.join("decomp/mods/lib/sd-boot-v1-preloaded-firmware");
    fs::write(work.join("preload-bindings.c"), "#include \"preloaded_firmware.h\"\nconst struct preloaded_config preloaded_config = {0};\n").unwrap();
    let include = format!("-I{}", preload_source.display());
    for (source, object) in [
        (preload_source.join("preloaded_firmware.c"), "preload.o"),
        (work.join("preload-bindings.c"), "preload-bindings.o"),
    ] {
        let mut args = common.to_vec();
        args.extend(["-Os", "-fno-unwind-tables", &include, "-c",
            source.to_str().unwrap(), "-o", object]);
        run(&cc, &args, &work);
    }
    fs::write(work.join("preload.ld"), "ENTRY(preloaded_discard)\nSECTIONS { .text 0x1a0000 : { *(.text*) } .rodata : { *(.rodata*) } .data : { *(.data*) } .bss : { *(.bss* COMMON) } /DISCARD/ : { *(.comment) *(.note*) *(.ARM*) } }\n").unwrap();
    run(&ld, &["-T", "preload.ld", "-o", "preload.elf", "preload.o", "preload-bindings.o"], &work);
    let bytes = fs::read(work.join("preload.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let mut program = Vec::new();
    for name in [".text", ".rodata", ".data", ".bss"] {
        if let Some(section) = elf.section_by_name(name).filter(|s| s.size() > 0) {
            let offset = (section.address() - PRELOAD_BASE) as usize;
            program.resize(offset + section.size() as usize, 0);
            if name != ".bss" {
                program[offset..].copy_from_slice(section.data().unwrap());
            }
        }
    }
    assert!(program.len() <= 0x1000, "Preloaded program exceeds its reservation");
    let offsets: serde_json::Map<_, _> = elf.symbols()
        .filter(|s| s.address() >= PRELOAD_BASE && s.name().is_ok_and(|n| n.starts_with("preloaded_")))
        .map(|s| (s.name().unwrap().to_string(), json!(s.address() - PRELOAD_BASE)))
        .collect();
    let preloaded = json!({
        "address": PRELOAD_BASE, "offset": image.len(), "size": program.len(), "symbols": offsets,
    });
    image.extend_from_slice(&program);
    let layout = serde_json::to_string_pretty(&json!({"ffinit": ffinit, "preloaded": preloaded})).unwrap() + "\n";
    let assets = root.join("fujimod/crates/recovery/assets");
    let bin = assets.join("sd-boot-v1-xp4-loader.generated.bin");
    let json = assets.join("sd-boot-v1-xp4-loader.generated.json");
    if check {
        assert!(fs::read(&bin).ok().as_deref() == Some(image.as_slice()), "{} differs", bin.display());
        assert!(fs::read_to_string(&json).ok().as_deref() == Some(layout.as_str()), "{} differs", json.display());
        println!("xp4 SD loader assets match ({} bytes)", image.len());
    } else {
        fs::create_dir_all(&assets).unwrap();
        for (path, data) in [(&bin, image.as_slice()), (&json, layout.as_bytes())] {
            let temporary = path.with_extension(format!("{}.tmp", std::process::id()));
            fs::write(&temporary, data).unwrap();
            fs::rename(&temporary, path).unwrap();
        }
        println!("wrote {} ({} bytes) and {}", bin.display(), image.len(), json.display());
    }
}
