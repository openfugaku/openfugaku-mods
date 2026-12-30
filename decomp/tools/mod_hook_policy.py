"""Hook declaration syntax and feature hook imports."""

from collections import Counter
from dataclasses import dataclass
from hashlib import sha256
import re
import struct

_COMMENT_OR_LITERAL = re.compile(r"""/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'""", re.S)
_ASSEMBLER_COMMENT = re.compile(r"@[^\n]*")
_C_HOOK = re.compile(
    r"\b((?:FM|X70)_(?:HOOK_\w+|OVERRIDE)|XPP_(?:ENTRY_\w+|(?:SHORT|LONG)_ENTRY_\w+|LONG_BRANCH|POINTER_HOOK)"
    r"|FM_ARM32_(?:SHORT|LONG)_ENTRY_ARGS\w*|X70MOD_(?:CODE_|RECORD_?))\s*(?=\()"
)
_ASM_HOOK = re.compile(r"^[ \t]*(?:[\w.$]+:[ \t]*)?"
                       r"((?:fm|x70)_(?:hook_\w+|override)|x70mod_(?:code_)?record)[ \t]+", re.M)
_ASM_RECORD = re.compile(r"^[ \t]*\.(?:section|pushsection)[ \t]+\.x70mod\.hooks\b", re.M)
_INLINE_ASM = re.compile(r"\b(?:asm|__asm|__asm__)\s*(?:(?:volatile|__volatile__)\s*)?\(")
_ASM_STRING = re.compile(r'"((?:\\.|[^"\\\n])*)"')
_STOCK_WORD_PREFIX = re.compile(r"\bX70_(?=(?:STOCK_WORD|TARGET_STOCK_WORD))")
_THUNKS = {"insn", "insn_target", "insn_call", "insn_replay", "long_branch", "pointer_reg", "record"}
# The compiler emits stock imports in these verified declaration records.
# Other references still need a dependency or a checked platform binding.
_FEATURE_RECORDS = {1, 2, 3, 8, 9, 13}
_TAB = "\t"


@dataclass(frozen=True)
class Declaration:
    line: int
    spelling: str
    form: str
    arguments: str

    @property
    def custom_thunk(self):
        return self.form in _THUNKS


def _form(name):
    if name == "FM_HOOK_LONG_BRANCH":
        return "long_branch"
    if name == "FM_HOOK_POINTER_REG":
        return "pointer_reg"
    for prefix in ("FM_HOOK_", "FM_HOOK_", "fm_hook_", "fm_hook_"):
        if name.startswith(prefix):
            return name[len(prefix):].lower()
    if name in ("FM_OVERRIDE", "FM_OVERRIDE", "fm_override", "fm_override"):
        return "override"
    if name.startswith(("X70MOD_", "x70mod_")):
        return "record"
    return "entry"


def _blank(match):
    return re.sub(r"[^\n]", " ", match[0])


def _argument_end(code, begin):
    depth = 0
    for index in range(begin, len(code)):
        char = code[index]
        if char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
            if depth == 0:
                return index + 1
    return len(code)


def _assembler_declarations(code, start_line):
    for match in _ASM_HOOK.finditer(code):
        name = match[1]
        end = code.find("\n", match.end())
        yield Declaration(start_line + code.count("\n", 0, match.start()), name, _form(name),
                          code[match.end():end if end != -1 else len(code)])
    for match in _ASM_RECORD.finditer(code):
        yield Declaration(start_line + code.count("\n", 0, match.start()), ".x70mod.hooks", "record", "")


def declarations(source, *, assembly=False):
    code = _COMMENT_OR_LITERAL.sub(_blank, source)
    if assembly:
        code = _ASSEMBLER_COMMENT.sub(_blank, code)
    for match in _C_HOOK.finditer(code):
        name = match[1]
        yield Declaration(code.count("\n", 0, match.start()) + 1, name, _form(name),
                          code[match.end():_argument_end(code, match.end())])
    yield from _assembler_declarations(code, 1)
    if not assembly:
        for match in _INLINE_ASM.finditer(code):
            line = code.count("\n", 0, match.start()) + 1
            strings = _ASM_STRING.findall(source, match.end(), _argument_end(code, match.end() - 1))
            assembler = "".join(strings).replace(r"\n", "\n").replace(r"\t", "\t")
            yield from _assembler_declarations(assembler, line)


def ratchet_keys(path, hooks):
    occurrences = Counter()
    for hook in hooks:
        arguments = "".join(_STOCK_WORD_PREFIX.sub("FM_", hook.arguments).split())
        digest = sha256(arguments.encode()).hexdigest()[:16]
        key = _TAB.join((path, hook.form, digest))
        occurrences[key] += 1
        yield f"{key}{_TAB}{occurrences[key]}", hook


def feature_stock_imports(elf):
    """Relocations that identify stock symbols in verified feature hook records."""
    from elftools.elf.relocation import RelocationSection

    hooks = elf.get_section_by_name(".x70mod.hooks")
    if hooks is None:
        return set()
    width, stock_offsets = (20, {4, 12}) if elf.elfclass == 32 else (40, {8, 24})
    data = hooks.data()
    authorized = set()
    for section in elf.iter_sections():
        if not isinstance(section, RelocationSection) or elf.get_section(section["sh_info"]).name != hooks.name:
            continue
        symbols = elf.get_section(section["sh_link"])
        for relocation in section.iter_relocations():
            offset = relocation["r_offset"]
            start, field = divmod(offset, width)
            if field not in stock_offsets or (start + 1) * width > len(data):
                continue
            kind, = struct.unpack_from("<I", data, start * width)
            if kind not in _FEATURE_RECORDS:
                continue
            symbol = symbols.get_symbol(relocation["r_info_sym"])
            if symbol["st_shndx"] == "SHN_UNDEF":
                authorized.add(symbol.name)
    return authorized
