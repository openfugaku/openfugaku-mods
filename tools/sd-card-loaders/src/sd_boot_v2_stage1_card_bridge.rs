//! Build the X-T1 NAND bootloader that starts the card bridge itself. It
//! shares the stage-1 entry code and config words with the EXR II NAND
//! bootloader; the image and layout go to out/firmware for the block builder.
use serde_json::json;
use std::{env, fs, path::PathBuf};

use super::sd_boot_v2_stage1_internal_flash::link_stage1_loader;

pub fn build() {
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let root = manifest.join("../..").canonicalize().unwrap();
    let facts_path =
        root.join("fujimod/catalog/firmware/xt1/5.52/sd-boot-v2-autostart.generated.json");
    let facts: serde_json::Value =
        serde_json::from_slice(&fs::read(&facts_path).expect("X-T1 NAND-boot catalog facts"))
            .expect("parse X-T1 NAND-boot catalog facts");
    let base = facts["code_space"]["address"]
        .as_u64()
        .expect("code-space address");
    let capacity = facts["code_space"]["capacity"]
        .as_u64()
        .expect("code-space capacity");
    let loader = root.join("firmware/exr-processor/sd-boot-v2-stage1-card-bridge");
    let shared = root.join("firmware/exr-processor/sd-boot-v2-stage1-internal-flash");
    let bridge = root.join("firmware/exr-processor/card-bridge");
    let method4 = root.join("decomp/mods/lib/method4");
    let fat32 = root.join("decomp/mods/lib/fat32-root-file");
    let image = link_stage1_loader(
        &root,
        "card-bridge-bootloader",
        &[
            shared.join("entry.S"),
            loader.join("card_bridge_loader.c"),
            bridge.join("card_bridge.c"),
            loader.join("card_bridge_platform.c"),
            loader.join("card_bridge_timer.c"),
            method4.join("method4.c"),
            fat32.join("fat32_root_file.c"),
        ],
        &[
            loader.join("card_bridge_facts.h"),
            bridge.join("include/fm_card_bridge.h"),
            bridge.join("card_bridge_transfer.h"),
            root.join("firmware/exr-processor/boot/kernel_timer.h"),
            loader.join("card_bridge_platform.h"),
            method4.join("include/fm_method4.h"),
            fat32.join("include/fm_fat32_root_file.h"),
        ],
        "",
        concat!(
            "\n  . = ALIGN(4); card_bridge_catalog = .;",
            "\n  LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0);",
            "\n  LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0);",
            "\n  . = ALIGN(4); card_bridge_result = .;",
            "\n  LONG(0); LONG(0); LONG(0); LONG(0); LONG(0);"
        ),
        true,
        base,
        capacity,
    );
    let symbols = &image.symbols;
    let layout = serde_json::to_string_pretty(&json!({
        "schema": 1,
        "base": base,
        "capacity": capacity,
        "image_bytes": image.bytes.len(),
        "entry": symbols["exr2_nand_entry"].0 - base,
        "firmware_id": symbols["exr2_nand_firmware_id"].0 - base,
        "config": symbols["sd_boot_v2_autostart_config"].0 - base,
        "save": symbols["exr2_nand_save"].0 - base,
        "result": symbols["card_bridge_result"].0 - base,
        "card_bridge_catalog": symbols["card_bridge_catalog"].0 - base,
    }))
    .unwrap()
        + "\n";
    let out = root.join("out/firmware/sd-boot-v2-stage1-card-bridge");
    fs::create_dir_all(&out).unwrap();
    fs::write(out.join("loader.bin"), &image.bytes).unwrap();
    fs::write(out.join("layout.json"), layout).unwrap();
    println!(
        "wrote {} ({} of {capacity} bytes)",
        out.join("loader.bin").display(),
        image.bytes.len()
    );
}
