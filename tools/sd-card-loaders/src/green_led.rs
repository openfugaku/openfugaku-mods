//! Compile a position-independent, stack-free terminal GPIO program.
use super::run;
use object::{Object, ObjectSection, ObjectSymbol};
use serde_json::json;
use std::{fs, path::PathBuf};

pub fn build(check: bool) {
    build_program(check, false);
    build_program(check, true);
}

fn build_program(check: bool, startup: bool) {
    let root = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../..")
        .canonicalize()
        .unwrap();
    for (arch, toolchain, prefix, cpu) in [
        (
            "arm",
            ".tools/camera-native-toolchain",
            "arm-linux-gnueabi",
            "arm1176jzf-s",
        ),
        (
            "aarch64",
            ".tools/toolchains/aarch64/native",
            "aarch64-none-elf",
            "cortex-a53",
        ),
    ] {
        if startup && arch == "aarch64" {
            continue;
        }
        let name = if startup { "early-led" } else { "green-led" };
        let tools = root.join(toolchain);
        let gcc = if arch == "arm" {
            "gcc-4.6.4"
        } else {
            "gcc-9.2.1"
        };
        let cc = tools.join(format!("{gcc}/bin/{prefix}-gcc"));
        let ld = tools.join(format!("binutils/bin/{prefix}-ld"));
        let work = root.join(format!("tools/sd-card-loaders/target/{name}-{arch}"));
        fs::create_dir_all(&work).unwrap();
        for (source, object) in [
            (if startup { "startup.S" } else { "entry.S" }, "entry.o"),
            ("led.c", "led.o"),
        ] {
            let source = root.join("decomp/mods/lib/boot-led").join(source);
            let cpu = format!("-mcpu={cpu}");
            let mut args = vec![
                "-Os",
                "-ffreestanding",
                "-fno-builtin",
                "-fomit-frame-pointer",
                "-fno-stack-protector",
                "-fno-unwind-tables",
                "-fno-asynchronous-unwind-tables",
                &cpu,
            ];
            if startup {
                args.push("-DBOOT_LED_STARTUP");
            }
            if arch == "arm" {
                args.extend(["-marm", "-mfloat-abi=soft", "-fcall-used-r4", "-ffixed-lr"]);
            } else {
                args.push("-mgeneral-regs-only");
            }
            args.extend(["-c", source.to_str().unwrap(), "-o", object]);
            run(&cc, &args, &work);
        }
        fs::write(work.join("led.ld"), "ENTRY(boot_led_entry)\nSECTIONS { .program 0 : { *(.entry) *(.text*) } /DISCARD/ : { *(.comment) *(.note*) *(.ARM*) *(.eh_frame*) } }\n").unwrap();
        run(
            &ld,
            &[
                "-T",
                "led.ld",
                "--no-undefined",
                "-o",
                "led.elf",
                "entry.o",
                "led.o",
            ],
            &work,
        );
        let bytes = fs::read(work.join("led.elf")).unwrap();
        let elf = object::File::parse(bytes.as_slice()).unwrap();
        let program = elf.section_by_name(".program").unwrap().data().unwrap();
        let config = elf
            .symbols()
            .find(|s| s.name().ok() == Some("boot_led_config"))
            .unwrap()
            .address();
        assert!(program.len() < 1024);
        let mut layout = json!({"schema":1,"size":program.len(),"config":config,"capacity":24});
        if startup {
            layout["resume"] = elf
                .symbols()
                .find(|s| s.name().ok() == Some("boot_led_resume"))
                .unwrap()
                .address()
                .into();
        }
        let layout = serde_json::to_string_pretty(&layout).unwrap() + "\n";
        for (suffix, data) in [("bin", program), ("json", layout.as_bytes())] {
            let path = root.join(format!(
                "fujimod/crates/recovery/assets/{name}-{arch}.generated.{suffix}"
            ));
            if check {
                assert_eq!(fs::read(&path).unwrap(), data, "{} differs", path.display());
            } else {
                fs::write(path, data).unwrap();
            }
        }
        println!("{name} {arch}: {} bytes", program.len());
    }
}
