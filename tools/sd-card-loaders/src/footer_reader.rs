//! Compile the loader footer reader; card construction supplies all bindings.
use super::run;
use object::{Object, ObjectSection, ObjectSymbol};
use serde_json::json;
use std::{fs, path::PathBuf};

pub fn build(check: bool) {
    let root = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../..")
        .canonicalize()
        .unwrap();
    let tools = crate::native_toolchain(&root);
    let work = root.join("tools/sd-card-loaders/target/footer-reader");
    fs::create_dir_all(&work).unwrap();
    let source = root.join("decomp/mods/lib/sd-boot-v1-image/footer_reader.c");
    run(
        &tools.join("gcc-4.6.4/bin/arm-linux-gnueabi-gcc"),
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
            source.to_str().unwrap(),
            "-o",
            "reader.o",
        ],
        &work,
    );
    fs::write(
        work.join("reader.ld"),
        r#"ENTRY(card_footer_read)
SECTIONS {
 .program 0x102000 : {
  *(.text .text.*) *(.rodata .rodata.*)
  . = ALIGN(4); card_footer_config = .; LONG(0); . += 32;
 }
 /DISCARD/ : { *(.comment) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) }
}
ASSERT(SIZEOF(.program) <= 0x1000, "Card footer reader exceeds its reservation")
"#,
    )
    .unwrap();
    run(
        &tools.join("binutils/bin/arm-linux-gnueabi-ld"),
        &[
            "-T",
            "reader.ld",
            "--no-undefined",
            "-o",
            "reader.elf",
            "reader.o",
        ],
        &work,
    );
    let bytes = fs::read(work.join("reader.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let program = elf.section_by_name(".program").unwrap().data().unwrap();
    let symbols: std::collections::BTreeMap<_, _> = elf
        .symbols()
        .filter_map(|s| Some((s.name().ok()?.to_string(), s.address())))
        .collect();
    let layout = serde_json::to_string_pretty(&json!({
        "schema": 1, "address": 0x102000, "size": program.len(),
        "entry": symbols["card_footer_read"]-0x102000,
        "config": symbols["card_footer_config"]-0x102000,
    }))
    .unwrap()
        + "\n";
    let assets = root.join("fujimod/crates/recovery/assets");
    let bin = assets.join("footer-reader.generated.bin");
    let json = assets.join("footer-reader.generated.json");
    if check {
        assert_eq!(fs::read(&bin).unwrap(), program);
        assert_eq!(fs::read_to_string(&json).unwrap(), layout);
        println!("footer reader assets match ({} bytes)", program.len());
    } else {
        fs::write(bin, program).unwrap();
        fs::write(json, layout).unwrap();
    }
}
