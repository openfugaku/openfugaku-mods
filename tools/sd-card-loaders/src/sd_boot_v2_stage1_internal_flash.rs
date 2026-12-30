//! Build the EXR II NAND bootloader placed in stage-1 code space.
use object::{Object, ObjectSection, ObjectSymbol};
use serde_json::json;
use std::{
    collections::BTreeMap,
    env, fs,
    path::{Path, PathBuf},
    process::Command,
};

use super::{copy_into, run};

pub fn build(check: bool) {
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let root = manifest.join("../..").canonicalize().unwrap();
    let facts_path = root.join("fujimod/catalog/firmware/x70/1.10/sd-boot-v2-autostart.generated.json");
    let facts: serde_json::Value = serde_json::from_slice(
        &fs::read(&facts_path).unwrap_or_else(|error| {
            panic!(
                "{}: {error}; run tools.bringup.sd_boot_v2_autostart_catalog --write first",
                facts_path.display()
            )
        }),
    )
    .expect("parse NAND-boot catalog facts");
    let base = facts["code_space"]["address"]
        .as_u64()
        .expect("NAND-boot code-space address");
    let capacity = facts["code_space"]["capacity"]
        .as_u64()
        .expect("NAND-boot code-space capacity");
    let source = root.join("firmware/exr-processor/sd-boot-v2-stage1-internal-flash");
    let image = link_stage1_loader(
        &root,
        "nand-bootloader",
        &[source.join("sd_boot_v2_stage1_internal_flash.c"), source.join("entry.S")],
        &[],
        "",
        "",
        false,
        base,
        capacity,
    );
    let (image, symbols) = (image.bytes, image.symbols);
    let table_save_bytes = symbols
        .get("exr2_command_table_save")
        .expect("command-table save buffer symbol missing")
        .1;
    let layout = serde_json::to_string_pretty(&json!({
        "schema": 1,
        "base": base,
        "capacity": capacity,
        "image_bytes": image.len(),
        "entry": symbols["exr2_nand_entry"].0 - base,
        "firmware_id": symbols["exr2_nand_firmware_id"].0 - base,
        "config": symbols["sd_boot_v2_autostart_config"].0 - base,
        "save": symbols["exr2_nand_save"].0 - base,
        "command_table_save_bytes": table_save_bytes,
    }))
    .unwrap()
        + "\n";
    let assets = root.join("fujimod/crates/recovery/assets");
    let bin = assets.join("sd-boot-v2-stage1-internal-flash.generated.bin");
    let json = assets.join("sd-boot-v2-stage1-internal-flash.generated.json");
    if check {
        assert_eq!(fs::read(&bin).unwrap(), image, "{} differs", bin.display());
        assert_eq!(
            fs::read_to_string(&json).unwrap(),
            layout,
            "{} differs",
            json.display()
        );
        println!(
            "EXR II NAND bootloader assets match ({} bytes)",
            image.len()
        );
    } else {
        fs::write(&bin, &image).unwrap();
        fs::write(&json, layout).unwrap();
        println!(
            "wrote {} ({} bytes) and {}",
            bin.display(),
            image.len(),
            json.display()
        );
    }
}

/// A stage-1 loader linked at the code-space base.
pub(crate) struct Stage1Image {
    pub bytes: Vec<u8>,
    /// Symbol name to (address, size).
    pub symbols: BTreeMap<String, (u64, u64)>,
}

/// Compiles `sources` (C and assembly) with the pinned GCC 4.6.4 and links
/// them into the stage-1 code space, after copying `headers` beside them.
/// Every loader gets the firmware id, the autostart config words and the
/// save area the shared entry code uses; `sections` adds input sections to
/// the image and `symbols` adds zero-filled areas after the save area. With
/// `thumb`, C files compile to Thumb-2; assembly keeps its own mode.
#[allow(clippy::too_many_arguments)]
pub(crate) fn link_stage1_loader(
    root: &Path,
    work_name: &str,
    sources: &[PathBuf],
    headers: &[PathBuf],
    sections: &str,
    symbols: &str,
    thumb: bool,
    base: u64,
    capacity: u64,
) -> Stage1Image {
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let toolchain = crate::native_toolchain(root);
    let cc = toolchain.join("gcc-4.6.4/bin/arm-linux-gnueabi-gcc");
    let ld = toolchain.join("binutils/bin/arm-linux-gnueabi-ld");
    let version = Command::new(&cc)
        .arg("-dumpversion")
        .output()
        .expect("pinned GCC 4.6.4 missing; see decomp/toolchain/macos/README.md");
    assert!(version.status.success(), "cannot inspect pinned GCC 4.6.4");
    assert_eq!(String::from_utf8_lossy(&version.stdout).trim(), "4.6.4");

    let work = manifest.join("target").join(work_name);
    if work.exists() {
        fs::remove_dir_all(&work).unwrap();
    }
    fs::create_dir_all(&work).unwrap();
    copy_into(&work, sources);
    copy_into(
        &work,
        &[
            root.join("decomp/mods/lib/sd-boot-v2-stage2-record/include/x70_ota_cycles.h"),
            root.join("decomp/mods/lib/sd-boot-v2-stage2-record/exr2/include/fm_stage2_layout.h"),
        ],
    );
    copy_into(&work, headers);
    let names: Vec<String> = sources
        .iter()
        .map(|source| source.file_name().unwrap().to_string_lossy().into_owned())
        .collect();
    for name in &names {
        let mode = if thumb && name.ends_with(".c") {
            "-mthumb"
        } else {
            "-marm"
        };
        run(
            &cc,
            &[
                "-std=gnu99",
                mode,
                "-mcpu=cortex-r4",
                "-mfloat-abi=soft",
                "-Os",
                "-ffreestanding",
                "-fno-builtin",
                "-fno-common",
                "-fno-stack-protector",
                "-fno-unwind-tables",
                "-fno-asynchronous-unwind-tables",
                "-mlong-calls",
                "-c",
                name,
                "-o",
                &format!("{name}.o"),
            ],
            &work,
        );
    }
    fs::write(
        work.join("loader.ld"),
        format!(
            r#"
ENTRY(exr2_nand_entry)
SECTIONS {{
 .loader {base:#x} : {{
  KEEP(*(.start))
  *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*){sections}
  /* NUL-terminated firmware id handed to stage 2 in r0. The block builder
   * writes this firmware's release identity here; the image ships zeroed. */
  . = ALIGN(4); exr2_nand_firmware_id = .;
  LONG(0); LONG(0); LONG(0); LONG(0);
  . = ALIGN(4); sd_boot_v2_autostart_config = .;
  LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0);
  . = ALIGN(4); exr2_nand_save = .;
  LONG(0); LONG(0);{symbols}
  . = ALIGN(4);
 }}
 /DISCARD/ : {{ *(.comment) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) }}
}}
ASSERT(SIZEOF(.loader) <= {capacity:#x}, "EXR II NAND bootloader exceeds stage-1 code space")
"#
        ),
    )
    .unwrap();
    let objects: Vec<String> = names.iter().map(|name| format!("{name}.o")).collect();
    let mut arguments = vec!["-T", "loader.ld", "--no-undefined", "-o", "loader.elf"];
    arguments.extend(objects.iter().map(String::as_str));
    run(&ld, &arguments, &work);
    let bytes = fs::read(work.join("loader.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let loader = elf.section_by_name(".loader").unwrap();
    let image = loader.data().unwrap().to_vec();
    assert!(!image.is_empty() && image.len() as u64 <= capacity);
    let symbols = elf
        .symbols()
        .filter_map(|s| Some((s.name().ok()?.to_string(), (s.address(), s.size()))))
        .collect();
    Stage1Image { bytes: image, symbols }
}
