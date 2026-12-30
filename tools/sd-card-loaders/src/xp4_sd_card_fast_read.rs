//! Compile the XP4 fast SD card read for FFINIT. The program is linked at 0;
//! SD card construction places it in FFINIT's zero gap at file 0x2000, applies
//! the recorded absolute-word fixups and writes the configuration and the two
//! FFINIT addresses its hooks continue at (`sd_card_fast_read_ffinit_load`,
//! `sd_card_fast_read_ffinit_enter_ram`).
//!
//! The pinned GCC 4.6.4 compiles the FFINIT template. This separate program
//! uses the `xprocessor4` profile's Arm Embedded GCC 7.3.1, so the
//! camera-proven template bytes stay unchanged.
//!
//! FFINIT runs with the MMU off, so every data access is Strongly-ordered and
//! an unaligned word or halfword access takes an alignment fault. GCC 7.3.1
//! assumes unaligned access for ARMv7-A unless told otherwise: an X-T3
//! SD card whose reader was built without
//! `-mno-unaligned-access` hung before the green LED, with `le32()` compiled
//! to `ldr r0, [r0]`. The same reader built with the flag
//! boots in about 10 s. The build therefore refuses an object that
//! permits unaligned access and any disassembled load or store whose
//! immediate offset is not a multiple of its access size.
use super::run;
use object::{Object, ObjectSection, ObjectSymbol};
use serde_json::json;
use std::{
    collections::BTreeMap,
    env, fs,
    path::{Path, PathBuf},
    process::Command,
};

const SYMBOLS: [&str; 8] = [
    "sd_card_fast_read",
    "sd_card_fast_read_crc32",
    "sd_card_fast_read_config",
    "sd_card_fast_read_status",
    "sd_card_fast_read_entry",
    "sd_card_fast_read_enter_ram",
    "sd_card_fast_read_ffinit_load",
    "sd_card_fast_read_ffinit_enter_ram",
];

/// FFINIT's zero gap from file 0x2000 to the template at 0x4000.
const RESERVATION: usize = 0x2000;

const FLAGS: [&str; 21] = [
    "-std=gnu99", "-marm", "-march=armv7-a", "-mcpu=cortex-a9", "-mfloat-abi=soft", "-Os",
    "-mno-unaligned-access", "-ffreestanding", "-fno-builtin", "-fno-common", "-fno-pic",
    "-mword-relocations", "-fno-jump-tables", "-fno-strict-aliasing",
    "-fno-delete-null-pointer-checks", "-fno-tree-loop-distribute-patterns",
    "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-Wall", "-Wextra", "-Werror",
];

pub fn build(check: bool) {
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let root = manifest.join("../..").canonicalize().unwrap();
    let bin = env::var_os("XP4_TOOLCHAIN_BIN").map(PathBuf::from).unwrap_or_else(|| {
        let host = if cfg!(target_os = "macos") { "macos" } else { "linux" };
        root.join(format!(".tools/arm-embedded-7.3.1-{host}/host/bin"))
    });
    let tool = |name: &str| bin.join(format!("arm-none-eabi-{name}"));
    let cc = tool("gcc");
    let version = Command::new(&cc).arg("-dumpversion").output().unwrap_or_else(|_| {
        panic!("Arm Embedded GCC 7.3.1 missing; see decomp/toolchain/README.md")
    });
    assert_eq!(String::from_utf8_lossy(&version.stdout).trim(), "7.3.1");
    let work = manifest.join("target/xp4-sd-card-fast-read");
    if work.exists() {
        fs::remove_dir_all(&work).unwrap();
    }
    fs::create_dir_all(&work).unwrap();
    let source = root.join("firmware/x-processor-4/sd-boot-v1-loader/sd_card_fast_read.c");
    let mut args = FLAGS.to_vec();
    args.extend(["-c", source.to_str().unwrap(), "-o", "read.o"]);
    run(&cc, &args, &work);
    let attributes = output(&tool("readelf"), &["-A", "read.o"], &work);
    assert!(
        !attributes.contains("Tag_CPU_unaligned_access"),
        "SD card fast read permits unaligned access:\n{attributes}"
    );
    fs::write(
        work.join("read.ld"),
        format!(
            r#"ENTRY(sd_card_fast_read)
SECTIONS {{
 .program 0 : {{
  *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*)
  . = ALIGN(4); *(.bss .bss.* COMMON) . = ALIGN(8);
 }}
 /DISCARD/ : {{ *(.comment) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) }}
}}
ASSERT(SIZEOF(.program) <= {RESERVATION:#x}, "SD card fast read exceeds its reservation")
"#
        ),
    )
    .unwrap();
    run(&tool("ld"), &["-T", "read.ld", "--no-undefined", "--emit-relocs", "-o", "read.elf", "read.o"], &work);
    let disassembly = output(&tool("objdump"), &["-d", "read.elf"], &work);
    let unaligned = unaligned_accesses(&disassembly);
    assert!(
        unaligned.is_empty(),
        "SD card fast read has unaligned loads or stores:\n{}",
        unaligned.join("\n")
    );
    let bytes = fs::read(work.join("read.elf")).unwrap();
    let elf = object::File::parse(bytes.as_slice()).unwrap();
    let section = elf.section_by_name(".program").unwrap();
    let program = section.data().unwrap().to_vec();
    assert_eq!(program.len() as u64, section.size(), "Program section has no file bytes");
    let symbols: BTreeMap<_, _> = elf
        .symbols()
        .filter_map(|s| Some((s.name().ok()?.to_string(), s.address())))
        .collect();
    let mut fixups = Vec::new();
    for (offset, relocation) in section.relocations() {
        let object::RelocationFlags::Elf { r_type } = relocation.flags() else {
            panic!("ELF relocation expected")
        };
        match r_type {
            // R_ARM_ABS32: an absolute word relative to the link address 0.
            2 => fixups.push(offset),
            // R_ARM_CALL, R_ARM_JUMP24: PC-relative within the program.
            28 | 29 => {}
            other => panic!("Unexpected ARM relocation: {other}"),
        }
    }
    fixups.sort_unstable();
    let layout = serde_json::to_string_pretty(&json!({
        "schema": 1,
        "size": program.len(),
        "symbols": SYMBOLS.iter().map(|name| (name.to_string(), json!(symbols[*name]))).collect::<serde_json::Map<_, _>>(),
        "fixups": fixups,
    }))
    .unwrap()
        + "\n";
    let assets = root.join("fujimod/crates/recovery/assets");
    let bin = assets.join("sd-boot-v1-xp4-sd-card-fast-read.generated.bin");
    let json = assets.join("sd-boot-v1-xp4-sd-card-fast-read.generated.json");
    if check {
        assert!(fs::read(&bin).ok().as_deref() == Some(program.as_slice()), "{} differs", bin.display());
        assert!(fs::read_to_string(&json).ok().as_deref() == Some(layout.as_str()), "{} differs", json.display());
        println!("XP4 SD card fast read assets match ({} bytes)", program.len());
    } else {
        fs::write(&bin, &program).unwrap();
        fs::write(&json, layout).unwrap();
        println!("wrote {} ({} bytes)", bin.display(), program.len());
    }
}

fn output(program: &Path, args: &[&str], work: &Path) -> String {
    let result = Command::new(program)
        .args(args)
        .current_dir(work)
        .output()
        .unwrap_or_else(|e| panic!("cannot run {}: {e}", program.display()));
    assert!(result.status.success(), "{} failed", program.display());
    String::from_utf8(result.stdout).unwrap()
}

/// Disassembled loads and stores whose immediate offset from a base other
/// than `sp` or `pc` is not a multiple of the access size (doublewords need
/// word alignment), and byte-assembly helpers compiled to a wider load.
fn unaligned_accesses(disassembly: &str) -> Vec<String> {
    let mut found = Vec::new();
    let mut function = "";
    for line in disassembly.lines() {
        if let Some((_, name)) = line.strip_suffix(">:").and_then(|l| l.split_once(" <")) {
            function = name;
            continue;
        }
        let mut fields = line.split('\t');
        let (Some(_address), Some(_word), Some(mnemonic), Some(operands)) =
            (fields.next(), fields.next(), fields.next(), fields.next())
        else {
            continue;
        };
        let Some(size) = access_size(mnemonic.trim()) else {
            continue;
        };
        if matches!(function, "le16" | "le32") && size > 1 {
            found.push(format!("{function} compiled to a wider load: {}", line.trim()));
            continue;
        }
        let Some((_, memory)) = operands.split_once('[') else {
            continue;
        };
        let memory = memory.split(']').next().unwrap_or("");
        let mut parts = memory.split(',').map(str::trim);
        if matches!(parts.next(), Some("sp" | "pc")) {
            continue;
        }
        let offset = parts
            .next()
            .and_then(|o| o.strip_prefix('#'))
            .and_then(|o| o.parse::<i64>().ok())
            .unwrap_or(0);
        if offset % size.min(4) != 0 {
            found.push(line.trim().to_string());
        }
    }
    found
}

/// Access size of a single-register load or store mnemonic, with an
/// optional condition code; `None` for anything else.
fn access_size(mnemonic: &str) -> Option<i64> {
    const CONDITIONS: [&str; 15] = [
        "", "eq", "ne", "cs", "cc", "hs", "lo", "mi", "pl", "hi", "ls", "ge", "lt", "gt", "le",
    ];
    let rest = mnemonic.strip_prefix("ldr").or_else(|| mnemonic.strip_prefix("str"))?;
    [("", 4), ("b", 1), ("sb", 1), ("h", 2), ("sh", 2), ("d", 8)]
        .into_iter()
        .find(|(suffix, _)| rest.strip_prefix(suffix).is_some_and(|c| CONDITIONS.contains(&c)))
        .map(|(_, size)| size)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn unaligned_accesses_from_the_hung_x_t3_reader_are_refused() {
        // objdump lines of the reader built without
        // -mno-unaligned-access, which hung the camera.
        let hung = "fff19f68 <le32>:\nfff19f68:\te5900000 \tldr\tr0, [r0]\nfff19f6c:\te12fff1e \tbx\tlr\n\n\
                    fff1a1a0 <volume>:\nfff1a1b8:\te1d3e0bb \tldrh\tlr, [r3, #11]\n\
                    fff1a204:\te1d301b3 \tldrh\tr0, [r3, #19]\n";
        assert_eq!(unaligned_accesses(hung).len(), 3);
        let aligned = "fff12000 <volume>:\nfff12004:\te5d3e00b \tldrb\tlr, [r3, #11]\n\
                       fff12008:\te5930004 \tldr\tr0, [r3, #4]\nfff1200c:\te1d300b2 \tldrh\tr0, [r3, #2]\n\
                       fff12010:\te59d3006 \tldr\tr3, [sp, #6]\nfff12014:\te1c320d8 \tldrd\tr2, [r3, #8]\n";
        assert!(unaligned_accesses(aligned).is_empty());
        assert_eq!(unaligned_accesses("0:\te1c320d6 \tldrdne\tr2, [r3, #6]\n").len(), 1);
    }
}
