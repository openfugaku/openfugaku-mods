//! Compile processor ROM facts and the complete firmware identity catalog to C.
use serde_json::Value;
use std::{fs, path::Path};

pub fn rom(root: &Path, work: &Path) -> Value {
    // The boot ROM every stage-1 firmware names; stage 2 calls into it.
    let hashes: std::collections::BTreeSet<String> = super::stage2::catalog_documents(root)
        .iter()
        .map(|path| {
            let firmware: Value =
                serde_json::from_slice(&fs::read(path.with_file_name("firmware.json")).unwrap())
                    .unwrap();
            firmware["boot_rom"]["content"]["sha256"].as_str().unwrap().to_owned()
        })
        .collect();
    assert_eq!(hashes.len(), 1, "EXR II requires one shared ROM interface");
    let hash = hashes.into_iter().next().unwrap();
    let rom: Value = serde_json::from_slice(
        &fs::read(root.join(format!("fujimod/catalog/boot-roms/{hash}.generated.json"))).unwrap(),
    )
    .unwrap();
    let mut header = String::new();
    for (name, key) in [
        ("INITIALIZE", "initialize"),
        ("PROBE", "probe_block_markers"),
        ("READ", "read_512_bytes"),
        ("LOAD", "load_blocks_dma"),
    ] {
        header += &format!(
            "#define FM_ROM_NAND_{name} {:#x}u\n",
            rom["nand"][key].as_u64().unwrap()
        );
    }
    header += &format!(
        "#define FM_ROM_POWER_HOLD {}u\n#define FM_ROM_POWER_MASK {}u\n",
        rom["power_hold"]["address"],
        1u64 << rom["power_hold"]["bit"].as_u64().unwrap()
    );
    fs::write(work.join("rom_facts.generated.h"), header).unwrap();
    rom
}

pub fn identities(root: &Path, work: &Path) {
    let doc: Value = serde_json::from_slice(
        &fs::read(root.join("fujimod/catalog/exr2-boot-identity.generated.json")).unwrap(),
    )
    .unwrap();
    assert_eq!(doc["section_table_bytes"], 1024);
    let rows = doc["firmwares"].as_array().unwrap();
    let mut ids = std::collections::BTreeSet::new();
    let mut hashes = std::collections::BTreeSet::new();
    let mut header = String::from(
        "static const struct { unsigned int offset; unsigned char digest[32]; char firmware[16]; } fm_boot_identities[] = {\n",
    );
    for row in rows {
        let id = row["firmware_id"].as_str().unwrap();
        let hash = row["section_table_sha256"].as_str().unwrap();
        assert!(id.len() < 16 && id.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'-'));
        assert!(ids.insert(id) && hashes.insert(hash));
        assert_eq!(hash.len(), 64);
        let bytes: Vec<String> = (0..64)
            .step_by(2)
            .map(|at| {
                format!(
                    "0x{:02x}",
                    u8::from_str_radix(&hash[at..at + 2], 16).unwrap()
                )
            })
            .collect();
        header += &format!(
            "{{ {}u, {{ {} }}, \"{id}\" }},\n",
            row["section_table_native_offset"],
            bytes.join(",")
        );
    }
    // Every published firmware must participate, including versions sharing stage 1.
    let count = super::stage2::catalog_documents(root).len();
    assert_eq!(rows.len(), count, "incomplete EXR II identity catalog");
    header += "};\n";
    let scan_bytes = super::stage2::catalog_documents(root).iter().map(|path| {
        let document: Value = serde_json::from_slice(&fs::read(path).unwrap()).unwrap();
        document["stage1"]["image_bytes"].as_u64().unwrap()
    }).max().unwrap();
    header += &format!("#define FM_STAGE1_SCAN_BYTES {scan_bytes}u\n");
    fs::write(work.join("boot_identity.generated.h"), header).unwrap();
}

/// The bodies whose SD card slot sits behind a card bridge on the EXR II SATA
/// host, by release identity, with the register windows stages 2 and 3 use.
pub fn card_bridges(root: &Path, work: &Path) {
    let identities: Value = serde_json::from_slice(
        &fs::read(root.join("fujimod/catalog/exr2-boot-identity.generated.json")).unwrap(),
    )
    .unwrap();
    let mut rows = String::new();
    for path in super::stage2::catalog_documents(root) {
        // catalog/firmware/<body>/<version>/<document>
        let body = path.ancestors().nth(2).unwrap().file_name().unwrap().to_str().unwrap();
        let document: Value = serde_json::from_slice(&fs::read(&path).unwrap()).unwrap();
        let body: Value = serde_json::from_slice(
            &fs::read(root.join(format!("fujimod/catalog/bodies/{body}/body.json"))).unwrap(),
        )
        .unwrap();
        let Some(nodes) = body["hardware"]["board"]["construction"]["nodes"].as_array() else {
            continue;
        };
        let window = |matches: &dyn Fn(&Value) -> bool| -> Option<u64> {
            let found: Vec<_> = nodes.iter().filter(|node| matches(&node["model"])).collect();
            assert!(found.len() <= 1, "{}: several nodes match one device", path.display());
            found.first().map(|node| node["windows"][0]["base"].as_u64().expect("device window"))
        };
        let Some(host) = window(&|model| {
            model["kind"] == "sata-host" && !model["hardware"]["card_bridge"].is_null()
        }) else {
            continue;
        };
        let timers = window(&|model| model["kind"] == "exr2-system-timers").expect("kernel timer window");
        let firmware = document["firmware_id"].as_str().unwrap();
        let identity = identities["firmwares"]
            .as_array()
            .unwrap()
            .iter()
            .filter_map(|row| row["firmware_id"].as_str())
            .find(|identity| identity.eq_ignore_ascii_case(firmware))
            .unwrap_or_else(|| panic!("{firmware} has no boot identity"));
        rows += &format!("{{ \"{identity}\", {host:#x}u, {timers:#x}u }},\n");
    }
    assert!(!rows.is_empty(), "no EXR II body with a card bridge in the catalog");
    fs::write(
        work.join("card_bridges.generated.h"),
        format!(
            "static const struct {{ char firmware[16]; unsigned int host; unsigned int timers; }} fm_card_bridges[] = {{\n{rows}}};\n"
        ),
    )
    .unwrap();
}
