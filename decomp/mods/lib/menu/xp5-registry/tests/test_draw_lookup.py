"""The draw-lookup thunks resume at their stock sites through relocations.

draw-lookup.S takes its hook sites from target fields, as numbers. A number as
the operand of an AArch64 `b` assembles as a displacement from the branch, not
as an address, and carries no relocation: on xe5-112 the thunks then jumped
SITE bytes past themselves and the app stopped after its first UI tick. This
assembles the library's draw files with the body's target header, links them
alone, and checks that every branch out of the thunks lands on the word after
a site.
"""
from pathlib import Path

from elftools.elf.elffile import ELFFile
import pytest

from decomp.tools import build_toolchain, mod, mod_ninja_compile, mod_ninja_link, strict_json

LIBRARY = Path(__file__).resolve().parents[1]
MODS = LIBRARY.parents[2]
# Four registry lookups, two tab compares.
SITES = ("menu_draw_row_site", "menu_draw_choice_site", "menu_draw_caption_site",
         "menu_draw_list_info_site", "menu_tab_ordinal_site", "menu_tab_key_site")


BASE = 0x380000
# The thunks' callees, placed anywhere in reach for the link.
CALLEES = ("FM_MenuStock_drawLookup", "FM_MenuStock_listInfoLookup", "FM_MenuStock_tabIdentity")


SCRIPT = f"""SECTIONS {{
  . = {BASE:#x};
  .text : {{ *(.text .text.*) }}
  /DISCARD/ : {{ *(.x70mod.*) *(.comment) *(.note.*) }}
}}
"""


def link(target_name, work):
    target = strict_json.load(MODS / "targets" / f"{target_name}.json")
    item = dict(library="menu/xp5-registry", architecture="aarch64",
                meta=strict_json.load(LIBRARY / "lib.json"))
    name, text = mod.library_target_header(item, target)
    (work / name).write_text(text, encoding="utf-8")
    (work / "draw-lookup.ld").write_text(SCRIPT, encoding="utf-8")
    toolchain = build_toolchain.resolve("arm-gnu-9.2.1-aarch64", mod.ROOT, None)
    flags = ("-I", str(work), "-I", str(MODS / "include"))
    objects = tuple(mod_ninja_compile.build_object(
        mod_ninja_compile.ObjectEdge(Path(toolchain.cc), LIBRARY / source, flags), root=work / "ninja")
        for source in ("draw-lookup.S", "draw-sites.S"))
    symbols = {callee: BASE + 0x10000 + 16 * i for i, callee in enumerate(CALLEES)}
    edge = mod_ninja_link.LinkEdge(Path(toolchain.ld), work / "draw-lookup.ld", objects,
                                   symbols=symbols, flags=("--entry=0",))
    return target, mod_ninja_link.build(edge, root=work / "ninja").elf


@pytest.mark.parametrize("target_name", ["xe5-112"])
def test_thunks_resume_at_the_word_after_each_site(target_name, tmp_path):
    target, output = link(target_name, tmp_path)
    with output.open("rb") as stream:
        text = ELFFile(stream).get_section_by_name(".text")
        start, code = text["sh_addr"], text.data()
    resumes = []
    for offset in range(0, len(code), 4):
        word = int.from_bytes(code[offset:offset + 4], "little")
        if word & 0xfc000000 == 0x14000000:  # B imm26
            delta = (word & 0x3ffffff) << 2
            delta -= (1 << 28) if delta & (1 << 27) else 0
            destination = start + offset + delta
            if not start <= destination < start + len(code):
                resumes.append(destination)
    assert sorted(resumes) == sorted(int(target[site], 0) + 4 for site in SITES)
