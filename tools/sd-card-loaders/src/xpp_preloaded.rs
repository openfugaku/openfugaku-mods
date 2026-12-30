//! Compile the Agate resident executable helper; construction supplies all bindings.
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
    let work = root.join("tools/sd-card-loaders/target/xpp-preloaded");
    fs::create_dir_all(&work).unwrap();
    let source = root.join("decomp/mods/lib/sd-boot-v1-image/xpp_preloaded.c");
    run(
        &tools.join("gcc-4.6.4/bin/arm-linux-gnueabi-gcc"),
        &[
            "-std=gnu99",
            "-marm",
            "-mcpu=cortex-a9",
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
        r#"ENTRY(card_xpp_preloaded)
SECTIONS {
 .program 0x100000 : {
  *(.text .text.*) *(.rodata .rodata.*)
  . = ALIGN(4); card_xpp_config = .; LONG(0); LONG(0); LONG(0);
  *(.data .data.*) *(.bss .bss.*) *(COMMON)
 }
 /DISCARD/ : { *(.comment) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) }
}
ASSERT(SIZEOF(.program) <= 0x50, "Agate preload helper exceeds its reservation")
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
    let config_address = symbols["card_xpp_config"] as u32;
    let references: Vec<_> = program
        .chunks_exact(4)
        .enumerate()
        .filter_map(|(i, word)| {
            (u32::from_le_bytes(word.try_into().unwrap()) == config_address).then_some(i * 4)
        })
        .collect();
    assert_eq!(references.len(), 1, "Expected one compiled config literal");
    let layout = serde_json::to_string_pretty(&json!({
        "schema": 4, "link_address": 0x100000, "size": program.len(),
        "config": symbols["card_xpp_config"]-0x100000,
        "preloaded": symbols["card_xpp_preloaded"]-0x100000,
        "config_reference": references[0],
    }))
    .unwrap()
        + "\n";
    let assets = root.join("fujimod/crates/recovery/assets");
    let bin = assets.join("xpp-preloaded.generated.bin");
    let json = assets.join("xpp-preloaded.generated.json");
    if check {
        assert_eq!(fs::read(&bin).unwrap(), program);
        assert_eq!(fs::read_to_string(&json).unwrap(), layout);
        println!("Agate preload assets match ({} bytes)", program.len());
    } else {
        fs::write(bin, program).unwrap();
        fs::write(json, layout).unwrap();
    }
}
