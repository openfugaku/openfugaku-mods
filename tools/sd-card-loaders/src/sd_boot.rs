//! Build the universal EXR II button-boot stage 1 using the shared ROM loader.
use super::run;
use object::{Object, ObjectSection};
use serde_json::json;
use std::{env, fs, path::PathBuf};

pub fn build(check: bool) {
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let root = manifest.join("../..").canonicalize().unwrap();
    let work = manifest.join("target/sd-boot");
    fs::create_dir_all(&work).unwrap();
    let rom = super::boot_facts::rom(&root, &work);
    let number = |v: &serde_json::Value| v.as_u64().unwrap();
    let config = format!(
        "const unsigned int sd_boot_v2_autostart_config[] = {{ {}, {}, {}, 0x1d000000, 0x1f000, 0, {}, {}, {}, {}, {}, {} }};\n",
        rom["routines"]["mount"],
        rom["routines"]["open"],
        rom["routines"]["read"],
        rom["power_hold"]["address"],
        rom["command_table"]["source"],
        rom["command_table"]["destination"],
        rom["command_table"]["bytes"],
        rom["filesystem_pointer"]["address"],
        1u64 << number(&rom["power_hold"]["bit"])
    );
    fs::write(work.join("config.generated.c"), config).unwrap();
    let tc = crate::native_toolchain(&root);
    let cc = tc.join("gcc-4.6.4/bin/arm-linux-gnueabi-gcc");
    let ld = tc.join("binutils/bin/arm-linux-gnueabi-ld");
    let sources = [
        root.join("firmware/exr-processor/sd-boot-v2-stage1-sd-card/entry.S"),
        root.join("firmware/exr-processor/sd-boot-v2-stage1-sd-card/loader.c"),
        root.join("firmware/exr-processor/sd-boot-v2-stage1-internal-flash/sd_boot_v2_stage1_internal_flash.c"),
        work.join("config.generated.c"),
    ];
    let include = root.join("firmware/exr-processor/boot");
    for (i, source) in sources.iter().enumerate() {
        run(
            &cc,
            &[
                "-std=gnu99",
                "-marm",
                "-mcpu=cortex-r4",
                "-Os",
                "-ffreestanding",
                "-fno-builtin",
                "-fno-common",
                "-fno-stack-protector",
                "-fno-unwind-tables",
                "-fno-asynchronous-unwind-tables",
                "-DFM_SD_BOOT_PROGRESS",
                "-I",
                ".",
                "-I",
                include.to_str().unwrap(),
                "-I",
                root.join("decomp/mods/lib/sd-boot-v2-stage2-record/include").to_str().unwrap(),
                "-I",
                root.join("decomp/mods/lib/sd-boot-v2-stage2-record/exr2/include").to_str().unwrap(),
                "-c",
                source.to_str().unwrap(),
                "-o",
                &format!("{i}.o"),
            ],
            &work,
        );
    }
    fs::write(
        work.join("loader.ld"),
        r#"
ENTRY(fm_sd_boot_v2_entry)
SECTIONS {
 .start 0 : { *(.start) }
 __source = SIZEOF(.start); __sram = 0xfff00800;
 .loader __sram : AT(__source) {
  *(.text*) *(.rodata*) *(.data*) *(.bss* COMMON)
  . = ALIGN(4);
 }
 __length = SIZEOF(.loader);
 /DISCARD/ : { *(.comment) *(.note*) *(.ARM*) }
}
ASSERT(__sram + __length <= 0xfff01000, "SD boot loader exceeds SRAM")
"#,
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
            "0.o",
            "1.o",
            "2.o",
            "3.o",
        ],
        &work,
    );
    let bytes = fs::read(work.join("loader.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let mut image = elf
        .section_by_name(".start")
        .unwrap()
        .data()
        .unwrap()
        .to_vec();
    image.extend_from_slice(elf.section_by_name(".loader").unwrap().data().unwrap());
    let layout = serde_json::to_string_pretty(
        &json!({"schema":1,"image_bytes":image.len(),"sram":0xfff00800u32}),
    )
    .unwrap()
        + "\n";
    let assets = root.join("fujimod/crates/recovery/assets");
    for (name, data) in [
        ("sd-boot-v2-stage1-sd-card.generated.bin", image.as_slice()),
        ("sd-boot-v2-stage1-sd-card.generated.json", layout.as_bytes()),
    ] {
        let path = assets.join(name);
        if check {
            assert_eq!(fs::read(&path).unwrap(), data, "{} differs", path.display());
        } else {
            fs::write(path, data).unwrap();
        }
    }
    println!("EXR II universal SD boot: {} bytes", image.len());
}
