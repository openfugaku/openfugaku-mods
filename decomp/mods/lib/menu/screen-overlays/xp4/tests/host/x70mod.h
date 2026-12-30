#define X70_SHARED
/* Host behavior checks retain the reference without the firmware ELF section. */
#define X70_TOOL_ENTRY(fn) \
    static const void *const x70mod_tool_entry_##fn \
    __attribute__((used)) = (const void *)&(fn)
