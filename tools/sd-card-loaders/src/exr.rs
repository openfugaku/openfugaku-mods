//! Build the EXR SD startup loader and ROM-file firmware reader.
use object::{Object, ObjectSection, ObjectSymbol};
use serde_json::json;
use std::{collections::BTreeMap, env, fs, path::PathBuf, process::Command};

use super::{copy_into, run};

const SRAM: u64 = 0xfff00800;
const FIRMWARE: u64 = 0x2000;

fn symbols(elf: &object::File<'_>) -> BTreeMap<String, u64> {
    elf.symbols()
        .filter_map(|symbol| Some((symbol.name().ok()?.to_string(), symbol.address())))
        .collect()
}

pub fn build(check: bool) {
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let root = manifest.join("../..").canonicalize().unwrap();
    let toolchain = crate::native_toolchain(&root);
    let cc = toolchain.join("gcc-4.6.4/bin/arm-linux-gnueabi-gcc");
    let ld = toolchain.join("binutils/bin/arm-linux-gnueabi-ld");
    let version = Command::new(&cc)
        .arg("-dumpversion")
        .output()
        .expect("pinned GCC 4.6.4 missing; see decomp/toolchain/macos/README.md");
    assert!(version.status.success(), "cannot inspect pinned GCC 4.6.4");
    assert_eq!(String::from_utf8_lossy(&version.stdout).trim(), "4.6.4");

    let work = manifest.join("target/exr");
    fs::create_dir_all(&work).unwrap();
    let source = root.join("firmware/exr-processor/sd-boot-v1-loader");
    copy_into(
        &work,
        &["loader.c", "entry.S", "firmware.c"].map(|name| source.join(name)),
    );
    for name in ["loader.c", "entry.S", "firmware.c"] {
        run(
            &cc,
            &[
                "-std=gnu99",
                "-marm",
                "-mcpu=cortex-r4",
                "-mfloat-abi=soft",
                "-Os",
                "-ffreestanding",
                "-fno-builtin",
                "-fno-common",
                "-fno-unwind-tables",
                "-fno-asynchronous-unwind-tables",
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
ENTRY(exr_entry)
SECTIONS {{
 .start 0 : {{ *(.start) }}
 exr_source = SIZEOF(.start);
 exr_sram = {SRAM:#x};
 .loader exr_sram : AT(exr_source) {{
  *(.text .text.*) *(.rodata .rodata.*)
  . = ALIGN(4); exr_config = .; LONG(0); LONG(0); LONG(0); LONG(0); LONG(0);
  . = ALIGN(4);
 }}
 exr_length = SIZEOF(.loader);
 /DISCARD/ : {{ *(.comment) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) }}
}}
ASSERT(exr_sram >= 0xfff00448, "Exr SD loader overlaps ROM filesystem workspace")
ASSERT(exr_sram + SIZEOF(.loader) <= 0xfff01000, "Exr SD loader overlaps ROM call stack")
"#
        ),
    )
    .unwrap();
    run(
        &ld,
        &[
            "-T",
            "loader.ld",
            "--no-undefined",
            "-o",
            "loader.elf",
            "entry.S.o",
            "loader.c.o",
        ],
        &work,
    );
    let bytes = fs::read(work.join("loader.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let start = elf.section_by_name(".start").unwrap();
    let loader = elf.section_by_name(".loader").unwrap();
    let mut image = start.data().unwrap().to_vec();
    image.extend_from_slice(loader.data().unwrap());
    let config = symbols(&elf)["exr_config"] - SRAM + start.size();
    let stage = json!({
        "offset": 0, "size": image.len(), "config": config,
        "sram": SRAM, "sram_size": loader.size(),
        "stack_bottom": 0xfff01000u64, "stack_top": 0xfff01ff8u64,
    });

    fs::write(
        work.join("firmware.ld"),
        r#"
ENTRY(exr_firmware_indexed)
SECTIONS {
 .program 0x2000 : {
  *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*)
  . = ALIGN(4); exr_firmware_config = .; LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0);
  *(.bss .bss.*) *(COMMON)
  . = ALIGN(4);
 }
 /DISCARD/ : { *(.comment) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) }
}
ASSERT(ADDR(.program) + SIZEOF(.program) <= 0x3000, "Exr reader exceeds loader reservation")
"#,
    )
    .unwrap();
    run(
        &ld,
        &[
            "-T",
            "firmware.ld",
            "--no-undefined",
            "-o",
            "firmware.elf",
            "firmware.c.o",
        ],
        &work,
    );
    let bytes = fs::read(work.join("firmware.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let program = elf.section_by_name(".program").unwrap().data().unwrap();
    let symbols = symbols(&elf);
    let offsets: BTreeMap<_, _> = [
        "exr_firmware_config",
        "exr_firmware_indexed",
        "exr_firmware_indexed4",
        "exr_firmware_indexed3",
    ]
    .into_iter()
    .map(|name| (name, symbols[name] - FIRMWARE))
    .collect();
    let firmware = json!({
        "address": FIRMWARE, "offset": image.len(), "size": program.len(), "symbols": offsets,
    });
    image.extend_from_slice(program);
    let layout = serde_json::to_string_pretty(&json!({
        "schema": 1, "image_bytes": image.len(), "stage": stage, "firmware": firmware,
    }))
    .unwrap()
        + "\n";
    let assets = root.join("fujimod/crates/recovery/assets");
    let bin = assets.join("sd-boot-v1-exr-loader.generated.bin");
    let json = assets.join("sd-boot-v1-exr-loader.generated.json");
    if check {
        assert_eq!(fs::read(&bin).unwrap(), image, "{} differs", bin.display());
        assert_eq!(
            fs::read_to_string(&json).unwrap(),
            layout,
            "{} differs",
            json.display()
        );
        println!("exr SD loader assets match ({} bytes)", image.len());
    } else {
        fs::create_dir_all(&assets).unwrap();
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
