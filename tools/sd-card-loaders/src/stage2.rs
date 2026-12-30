//! Build the EXR II stage-2 program loaded from FM_EXR2.BIN.
use object::{Object, ObjectSection, ObjectSymbol};
use serde_json::json;
use std::{collections::BTreeMap, env, fs, path::Path, path::PathBuf, process::Command};

use super::run;

const BASE: u64 = 0x1d000000;
const CAPACITY: u64 = 0x20000;
const IMAGE_LIMIT: u64 = 0x1f000;
const STAGE3_BASE: u64 = 0x1d020000;
const STACK_BYTES: u64 = 0x4000;
const RECORD_BASE: u64 = 0x1d01ff00;
const RECORD_BYTES: u64 = 64;

/// The stage-2 facts that must hold on every EXR II body.
#[derive(Clone, Debug, PartialEq, Eq)]
struct ProcessorFacts {
    file: String,
    load_address: u64,
    load_capacity: u64,
    code_low: u64,
    code_high: u64,
    sd_host: u64,
    sd_initialization_clock: u64,
    sd_transfer_clock: u64,
}

/// Fail the build when a body's catalog facts differ from `stage2_facts.h`.
///
/// One `FM_EXR2.BIN` serves every EXR II body, so the header's processor facts
/// must hold on all of them. This reads every published NAND-boot document,
/// follows its boot-ROM reference, and compares each with the header.
fn check_processor_facts(root: &Path) {
    let header = fs::read_to_string(root.join("firmware/exr-processor/sd-boot-v2-stage2/stage2_facts.h"))
        .expect("read firmware/exr-processor/sd-boot-v2-stage2/stage2_facts.h");
    let numbers = header_numbers(&header);
    let define = |name: &str| -> u64 {
        *numbers
            .get(name)
            .unwrap_or_else(|| panic!("stage2_facts.h does not define {name}"))
    };
    let base = define("FM_STAGE2_BASE");
    let capacity = define("FM_STAGE2_CAPACITY");
    let stage3_base = define("FM_STAGE3_BASE");
    assert_eq!(
        (base, capacity, stage3_base),
        (BASE, CAPACITY, STAGE3_BASE),
        "stage2_facts.h and the stage-2 linker layout disagree"
    );
    let expected = ProcessorFacts {
        file: header_string(&header, "FM_STAGE2_FILE"),
        load_address: base,
        load_capacity: capacity + define("FM_STAGE3_CAPACITY"),
        code_low: define("FM_STAGE2_BOOTLOADER_LOW"),
        code_high: define("FM_STAGE2_BOOTLOADER_HIGH"),
        sd_host: define("FM_STAGE2_SD_BASE"),
        sd_initialization_clock: define("FM_STAGE2_SD_INITIALIZATION_CLOCK"),
        sd_transfer_clock: define("FM_STAGE2_SD_TRANSFER_CLOCK"),
    };
    let documents = catalog_documents(root);
    assert!(
        !documents.is_empty(),
        "no NAND-boot catalog documents under {}; run tools.bringup.sd_boot_v2_autostart_catalog --write",
        root.join("fujimod/catalog/firmware").display()
    );
    for path in &documents {
        let document = read_json(path);
        let firmware = document["firmware_id"].as_str().unwrap_or("?").to_string();
        let observed = observed_facts(root, &document, path, &firmware);
        assert_eq!(
            observed,
            expected,
            "{firmware}: {} states stage-2 facts that differ from stage2_facts.h",
            path.display()
        );
    }
}

/// Every published `sd-boot-v2-autostart.generated.json`, in a stable order.
pub(super) fn catalog_documents(root: &Path) -> Vec<PathBuf> {
    let mut documents = Vec::new();
    for body in fs::read_dir(root.join("fujimod/catalog/firmware")).expect("catalog firmware directory") {
        let body = body.expect("catalog body entry").path();
        if !body.is_dir() {
            continue;
        }
        for version in fs::read_dir(&body).expect("catalog body directory") {
            let path = version.expect("catalog version entry").path().join("sd-boot-v2-autostart.generated.json");
            if path.is_file() {
                documents.push(path);
            }
        }
    }
    documents.sort();
    documents
}

fn read_json(path: &Path) -> serde_json::Value {
    serde_json::from_slice(&fs::read(path).unwrap_or_else(|error| panic!("{}: {error}", path.display())))
        .unwrap_or_else(|error| panic!("{}: {error}", path.display()))
}

/// The stage-2 facts one NAND-boot document and its boot-ROM document state.
fn observed_facts(
    root: &Path,
    document: &serde_json::Value,
    path: &Path,
    firmware: &str,
) -> ProcessorFacts {
    let number = |value: &serde_json::Value, field: &str| -> u64 {
        value
            .as_u64()
            .unwrap_or_else(|| panic!("{firmware}: {} has no {field}", path.display()))
    };
    let load = &document["load_range"];
    let code = &document["code_space"];
    let code_low = number(&code["address"], "code_space.address");
    let sha = document["boot_rom"]
        .as_str()
        .unwrap_or_else(|| panic!("{firmware}: {} has no boot_rom", path.display()));
    let rom_path = root.join("fujimod/catalog/boot-roms").join(format!("{sha}.generated.json"));
    let rom = read_json(&rom_path);
    let sd = &rom["sd"];
    ProcessorFacts {
        file: load["file"]
            .as_str()
            .unwrap_or_else(|| panic!("{firmware}: {} has no load_range.file", path.display()))
            .to_string(),
        load_address: number(&load["address"], "load_range.address"),
        load_capacity: number(&load["capacity"], "load_range.capacity"),
        code_low,
        code_high: code_low + number(&code["capacity"], "code_space.capacity"),
        sd_host: number(&sd["host"], "sd.host"),
        sd_initialization_clock: number(&sd["initialization_clock"], "sd.initialization_clock"),
        sd_transfer_clock: number(&sd["transfer_clock"], "sd.transfer_clock"),
    }
}

/// Integer `#define` values in a header, with any `u`/`U` suffix removed.
fn header_numbers(header: &str) -> BTreeMap<String, u64> {
    let mut values = BTreeMap::new();
    for line in header.lines() {
        let Some(rest) = line.trim().strip_prefix("#define ") else {
            continue;
        };
        let mut words = rest.split_whitespace();
        let (Some(name), Some(text)) = (words.next(), words.next()) else {
            continue;
        };
        let text = text.trim_end_matches(['u', 'U']);
        let number = match text.strip_prefix("0x") {
            Some(hex) => u64::from_str_radix(hex, 16).ok(),
            None => text.parse().ok(),
        };
        if let Some(number) = number {
            values.insert(name.to_string(), number);
        }
    }
    values
}

/// The quoted value of a string `#define`.
fn header_string(header: &str, name: &str) -> String {
    let prefix = format!("#define {name} \"");
    header
        .lines()
        .find_map(|line| line.trim().strip_prefix(&prefix))
        .and_then(|rest| rest.split('"').next())
        .unwrap_or_else(|| panic!("stage2_facts.h does not define {name}"))
        .to_string()
}

pub(crate) fn sources(root: &Path, settings_generated: &Path) -> Vec<(&'static str, PathBuf)> {
    let lib = root.join("decomp/mods/lib");
    let stage2 = root.join("firmware/exr-processor/sd-boot-v2-stage2");
    let sources = [
        ("entry.S", stage2.join("entry.S")),
        ("chain_stub.S", stage2.join("chain_stub.S")),
        ("stage2.c", stage2.join("stage2.c")),
        ("down.c", stage2.join("down.c")),
        ("identity.c", stage2.join("identity.c")),
        ("sha256.c", root.join("repos/mbedtls/library/sha256.c")),
        ("platform_util.c", root.join("repos/mbedtls/library/platform_util.c")),
        ("sd_host.c", lib.join("sd-host/exr2/sd_host.c")),
        ("sd_card.c", lib.join("sd-host/exr2/sd_card.c")),
        ("sd_transfer.c", lib.join("sd-host/exr2/sd_transfer.c")),
        ("fat_device.c", lib.join("sd-fat-device/fat_device.c")),
        ("boot_card_bridge.c", root.join("firmware/exr-processor/boot/boot_card_bridge.c")),
        ("card_bridge.c", root.join("firmware/exr-processor/card-bridge/card_bridge.c")),
        ("card_bridge_volume.c", root.join("firmware/exr-processor/card-bridge/card_bridge_volume.c")),
        ("caches.c", lib.join("caches/caches.c")),
        ("caches_provider.c", lib.join("caches/exr2/provider.c")),
        ("cache_armv7.c", lib.join("caches/exr2/arch/arm32/cache_armv7.c")),
        ("boot_caches.c", lib.join("exr2-boot-caches/boot_caches.c")),
        ("ff.c", lib.join("fatfs/upstream/ff.c")),
        ("diskio.c", lib.join("fatfs/diskio.c")),
        ("fatfs.c", lib.join("fatfs/fatfs.c")),
        ("fatfs_store.c", lib.join("fatfs-store/store.c")),
        ("stage2_record.c", lib.join("sd-boot-v2-stage2-record/stage2_record.c")),
        ("boot_message.c", lib.join("boot-message/boot_message.c")),
        ("ota_store.c", lib.join("sd-boot-v2-store/ota_store.c")),
        ("settings_json.c", lib.join("settings/json.c")),
        ("json.c", lib.join("json/json.c")),
        ("string.c", lib.join("libc/string.c")),
    ];
    let extra: [(&str, PathBuf); 8] = [
        ("actions.c", settings_generated.join("actions.c")),
        ("bindings.c", settings_generated.join("bindings.c")),
        ("division_by_zero.c", lib.join("compiler-runtime/arch/arm32/division_by_zero.c")),
        ("ota-release-file.c", lib.join("sd-boot-v2-documents/generated/ota-release-file.generated.c")),
        ("ota-release-manifest.c", lib.join("sd-boot-v2-documents/generated/ota-release-manifest.generated.c")),
        ("ota-system-manifest.c", lib.join("sd-boot-v2-documents/generated/ota-system-manifest.generated.c")),
        ("ota-state.c", lib.join("sd-boot-v2-documents/generated/ota-state.generated.c")),
        ("ota-networks.c", lib.join("sd-boot-v2-documents/generated/ota-networks.generated.c")),
    ];
    sources.into_iter().chain(extra).collect()
}

pub fn build(check: bool) {
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let root = manifest.join("../..").canonicalize().unwrap();
    check_processor_facts(&root);
    let lib = root.join("decomp/mods/lib");
    let settings_generated = env::var_os("X70_SETTINGS_GENERATED_DIR")
        .map(PathBuf::from)
        .expect("canonical settings codec bundle missing; request it through the mod Ninja asset graph")
        .canonicalize()
        .expect("canonical settings codec bundle path is unavailable");
    for member in ["actions.c", "actions.generated.h", "bindings.c", "bindings.generated.h"] {
        assert!(settings_generated.join(member).is_file(), "settings codec bundle omits {member}");
    }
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

    let output = root.join("out/firmware/exr-processor/sd-boot-v2-stage2");
    let bin = output.join("sd-boot-v2-stage2.generated.bin");
    let json = bin.with_extension("json");
    let work = output.join(if check { "check" } else { "target" });
    if work.exists() {
        fs::remove_dir_all(&work).unwrap();
    }
    fs::create_dir_all(&work).unwrap();

    super::boot_facts::rom(&root, &work);
    super::boot_facts::identities(&root, &work);
    super::boot_facts::card_bridges(&root, &work);
    let stage2 = root.join("firmware/exr-processor/sd-boot-v2-stage2");
    let include = [
        root.join("firmware/exr-processor/boot"),
        root.join("repos/mbedtls/include"),
        root.join("repos/mbedtls/library"),
        stage2.clone(),
        stage2.join("include"),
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
        lib.join("boot-message/include"),
        lib.join("sd-boot-v2-store/include"),
        lib.join("sd-boot-v2-documents/include"),
        lib.join("sd-boot-v2-documents/generated"),
        lib.join("settings/include"),
        lib.join("json/include"),
        settings_generated.clone(),
        lib.join("settings"),
        lib.join("libc/include"),
        lib.join("caches/include"),
        lib.join("caches/exr2/include"),
        lib.join("compiler-runtime/include"),
        lib.join("exr2-boot-caches/include"),
        lib.join("mbedtls/include/freestanding"),
    ];
    let sources = sources(&root, &settings_generated);
    let mut objects = Vec::new();
    let mut dependencies = Vec::new();
    for (name, source) in &sources {
        let object = format!("{name}.o");
        let mut arguments = vec![
            "-DMBEDTLS_CONFIG_FILE=\"hash_config.h\"",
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
        // These headers are produced inside this edge from the catalog
        // inputs. Keep them out of -MMD so they never invalidate their producer.
        arguments.extend(["-isystem", work.to_str().unwrap()]);
        for directory in &include {
            arguments.push("-I");
            arguments.push(directory.to_str().unwrap());
        }
        let depfile = work.join(format!("{name}.d"));
        arguments.extend(["-MMD", "-MF", depfile.to_str().unwrap(), "-MQ", bin.to_str().unwrap()]);
        arguments.push(source.to_str().unwrap());
        arguments.push("-o");
        arguments.push(&object);
        run(&cc, &arguments, &work);
        dependencies.extend(fs::read(depfile).unwrap());
        objects.push(object);
    }

    fs::write(
        work.join("stage2.ld"),
        format!(
            r#"
ENTRY(fm_stage2_entry)
SECTIONS {{
 .stage2 {BASE:#x} : {{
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
 .stage2_stack (NOLOAD) : {{
  . = ALIGN(8);
  __stack_bottom = .;
  . += {STACK_BYTES:#x};
  __stack_top = .;
 }}
 /DISCARD/ : {{ *(.comment) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) *(.eh_frame*) }}
}}
ASSERT(SIZEOF(.stage2) <= {IMAGE_LIMIT:#x}, "stage 2 image exceeds its chainable limit")
ASSERT(__stack_top <= {RECORD_BASE:#x}, "stage 2 BSS and stack reach the boot record")
"#
        ),
    )
    .unwrap();
    let mut link: Vec<String> = vec![
        "-T".into(),
        "stage2.ld".into(),
        "--gc-sections".into(),
        "--no-undefined".into(),
        "-o".into(),
        "stage2.elf".into(),
        "--start-group".into(),
    ];
    link.extend(objects.iter().cloned());
    link.push(runtime.to_string_lossy().into_owned());
    link.push("--end-group".into());
    let link_refs: Vec<&str> = link.iter().map(String::as_str).collect();
    run(&ld, &link_refs, &work);
    run(&objcopy, &["-O", "binary", "stage2.elf", "stage2.bin"], &work);

    let image = fs::read(work.join("stage2.bin")).unwrap();
    assert!(!image.is_empty() && image.len() as u64 <= IMAGE_LIMIT);
    let bytes = fs::read(work.join("stage2.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let symbols: BTreeMap<_, _> = elf
        .symbols()
        .filter_map(|s| Some((s.name().ok()?.to_string(), s.address())))
        .collect();
    let bss = elf.section_by_name(".bss").unwrap();
    let stack = elf.section_by_name(".stage2_stack").unwrap();
    let layout = serde_json::to_string_pretty(&json!({
        "schema": 1,
        "base": BASE,
        "capacity": CAPACITY,
        "image_bytes": image.len(),
        "entry": symbols["fm_stage2_entry"] - BASE,
        "main": symbols["fm_stage2_main"] - BASE,
        "chain_stub": symbols["fm_stage2_chain_stub"] - BASE,
        "chain_stub_bytes": symbols["fm_stage2_chain_stub_end"] - symbols["fm_stage2_chain_stub"],
        "bss_start": symbols["__bss_start"] - BASE,
        "bss_end": symbols["__bss_end"] - BASE,
        "bss_bytes": bss.size(),
        "stack_bytes": stack.size(),
        "stack_top": symbols["__stack_top"] - BASE,
        "record_base": RECORD_BASE,
        "record_bytes": RECORD_BYTES,
        "stage3_base": STAGE3_BASE,
    }))
    .unwrap()
        + "\n";
    if check {
        assert_eq!(fs::read(&bin).unwrap(), image, "{} differs", bin.display());
        assert_eq!(fs::read_to_string(&json).unwrap(), layout, "{} differs", json.display());
        println!("EXR II stage 2 image matches ({} bytes)", image.len());
    } else {
        fs::write(bin.with_extension("bin.d"), dependencies).unwrap();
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
